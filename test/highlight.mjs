// node test/highlight.mjs [folder of Markdown…]: code with colours and without has to
// be the same text, of random code in each language and of the files in the folders.
import { spawnSync } from "node:child_process";
import {
  cpSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const program = process.env.PLUMELET ?? join(root, "build/plumelet-check");
const work = mkdtempSync(join(tmpdir(), "plumelet-highlight-"));
const pages = join(work, "src/pages");
cpSync(join(root, "starter"), work, { recursive: true });
rmSync(pages, { recursive: true });
mkdirSync(pages);
writeFileSync(join(work, "src/layouts/main.html"), "{{ raw body }}");
writeFileSync(
  join(work, "routes.config.json"),
  JSON.stringify({ basePath: { en: "" }, routes: [] }),
);

const languages =
  "bash js python json yaml toml html vue svelte css sql dockerfile makefile nginx c cpp java go rust ruby r none".split(
    " ",
  );
const parts = [
  ..."\"'`\\/#*-<>&;:=.,(){}[]$@!|~+ \n\t",
  ..."\n\n\n      ",
  ..."if for a x1 é 12 1.5 0xff true null # // /* */ <!-- --> \"\"\" ''' -- $# &amp; &lt; </code> https://x.y <span> key: key= <script> </script> <style> </style> {{ }} {#if {:else} <a :b='c'> --- <!-- \\".split(
    " ",
  ),
];
let seed = 1;
const random = (n) => (seed = (seed * 48271) % 2147483647) % n;
const COUNT = 3000;
for (let i = 0; i < COUNT; i++) {
  let text = "";
  for (let n = random(60); n--;) text += parts[random(parts.length)];
  text = text.replaceAll("```", "``");
  const language = languages[i % languages.length];
  writeFileSync(
    join(pages, `random-${i}.md`),
    `[a](/b)\n\n\`\`\`${language}\n${text}\n\`\`\`\n\n[c](/d)\n`,
  );
}
let files = 0;
for (const folder of process.argv.slice(2)) {
  for (const name of readdirSync(folder, { recursive: true }))
    if (name.endsWith(".md")) {
      // Without the frontmatter, which is not the same everywhere
      const text = readFileSync(join(folder, name), "utf8").replace(/^---\n[^]*?\n---\n/, "");
      writeFileSync(join(pages, `file-${files++}.md`), `\n${text}`);
    }
}

const build = (highlight) => {
  writeFileSync(
    join(work, "site.json"),
    JSON.stringify({ highlight, redirect: false, sitemaps: false }),
  );
  const { status, stderr } = spawnSync(program, [work, "--all"], {
    encoding: "utf8",
    maxBuffer: 1e9,
  });
  if (status) throw new Error(stderr);
  const dist = join(work, "dist");
  return new Map(
    readdirSync(dist)
      .filter((name) => /^(random|file)-.*html$/.test(name))
      .map((name) => [name, readFileSync(join(dist, name), "utf8")]),
  );
};
const without = build(false);
const colours = build(true);
let spans = 0;
let different = 0;
for (const [name, html] of colours) {
  const plain = html.replace(/<span class="[kscn]">([^<]*)<\/span>/g, (_, text) => (spans++, text));
  // What was in the page already goes from both
  const before = without.get(name).replace(/<span class="[kscn]">([^<]*)<\/span>/g, "$1");
  if (plain === before) continue;
  if (different++ < 3) console.log(name, "\n", before.slice(0, 600), "\n", plain.slice(0, 600));
}
rmSync(work, { recursive: true });
console.log(`${colours.size} pages, ${spans} colours, ${different} different`);
process.exit(different || colours.size < COUNT || !spans ? 1 : 0);
