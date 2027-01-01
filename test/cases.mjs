// node --test test/cases.mjs: pages in test/cases/ give the HTML next to them, on each
// machine, with assembly and without. After a change that is meant:
//   UPDATE=1 node test/cases.mjs, and read the difference in git.
// Then the examples of CommonMark's own specification.
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import {
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { after, test } from "node:test";
import { fileURLToPath } from "node:url";
import { minifyHtml } from "../node_modules/vite-ssr-i18n-basic/plugins/utils/minify-html.js";
import { run } from "./run.mjs";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const program = process.env.PLUMELET ?? join(root, "build/plumelet");
const cases = join(root, "test/cases");
const names = readdirSync(cases)
  .filter((name) => name.endsWith(".md"))
  .map((name) => name.slice(0, -3));

const build = (env) => {
  const work = mkdtempSync(join(tmpdir(), "plumelet-cases-"));
  after(() => rmSync(work, { recursive: true }));
  mkdirSync(join(work, "src/layouts"), { recursive: true });
  mkdirSync(join(work, "src/data"));
  for (const name of names)
    cpSync(join(cases, `${name}.md`), join(work, "src/pages", `${name}.md`), { recursive: true });
  writeFileSync(join(work, "src/data/en.json"), "{}");
  writeFileSync(join(work, "src/layouts/main.html"), "{{ raw body }}");
  writeFileSync(join(work, "routes.config.json"), '{"basePath":{"en":""},"routes":[]}');
  writeFileSync(
    join(work, "site.json"),
    '{"diagrams":true,"highlight":true,"redirect":false,"sitemaps":false}',
  );
  const { status, stdout, stderr } = spawnSync(program, [work], {
    encoding: "utf8",
    env: { ...process.env, ...env },
  });
  assert.equal(status, 0, stdout + stderr);
  return (name) => readFileSync(join(work, "dist", `${name}.html`), "utf8");
};
// A line for each block, to read a difference
const lines = (html) =>
  `${html.replace(/(<\/(?:p|h\d|ul|ol|li|tr|pre|blockquote|div|details|text|g)>) ?/g, "$1\n").trimEnd()}\n`;

const page = build({});
const plain = build({ NO_ASSEMBLY: "1" });
for (const name of names) {
  test(`case: ${name}`, () => {
    const file = join(cases, `${name}.html`);
    const html = lines(page(name));
    if (process.env.UPDATE) writeFileSync(file, html);
    assert.equal(html, readFileSync(file, "utf8"));
    assert.equal(page(name), plain(name));
  });
}

const fuzz = join(root, "build/fuzz");
test(
  "the examples of the specification of CommonMark",
  { skip: !existsSync(fuzz) && "build/fuzz is not built" },
  () => {
    const { tests } = createRequire(import.meta.url)("commonmark-spec");
    const ours = run(
      fuzz,
      "render",
      tests.map(({ markdown }) => markdown.replaceAll("→", "\t")),
    );
    // A link to target.md leads to its page, and addresses are links without <>
    const other = [];
    tests.forEach(({ number, html }, i) => {
      const expected = minifyHtml(html.replaceAll("→", "\t"));
      const found = ours[i].replace(/(<h\d) id="[^"]*"/g, "$1");
      // Spaces next to an element of a list show nothing
      const same = (text) =>
        text
          .replace(/\s+/g, " ")
          .replace(/ ?\/>/g, ">")
          .replace(/ ?(<\/?(?:li|ul|ol)\b[^>]*>) ?/g, "$1")
          .replace(/(<li>[^<]*) (?=<(?:blockquote|pre)>)/g, "$1")
          .trim();
      if (same(found) !== same(expected)) other.push(number);
    });
    assert.deepEqual(other, [484, 608, 611, 612]);
  },
);
