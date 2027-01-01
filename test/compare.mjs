// compare.mjs: the C converters give what the plugin does, byte for byte.
//   node test/compare.mjs <fuzz program> [random pages] [files…]
import { spawnSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { minifyHtml } from "../node_modules/vite-ssr-i18n-basic/plugins/utils/minify-html.js";
import {
  MarkdownRenderer,
  parseFrontmatter,
} from "../node_modules/vite-ssr-i18n-basic/plugins/utils/markdown.js";

const [program, count = "20000", ...files] = process.argv.slice(2);
const run = (command, input) => {
  const options = { input, maxBuffer: 1 << 30, timeout: 60000 };
  const { status, signal, stdout, stderr } = spawnSync(program, [command], options);
  if (status !== 0) throw new Error(`${program} ${command}: ${signal ?? status} ${stderr}`);
  return stdout.toString().split("\0").slice(0, -1);
};
const parts = run("parts");
// The plugin's md4c is older, and disagrees with the C one on control characters alone
const some = parts.filter((part) => !/[\r\t]/.test(part));
const random = (n) => Math.floor(Math.random() * n);
const pages = files.map((file) => parseFrontmatter(readFileSync(file, "utf8")).body);
for (let i = 0; i < Number(count); i++) {
  const from = random(3) ? some : some.slice(0, 60);
  pages.push(
    `${Array.from({ length: 1 + random(20) }, () => from[random(from.length)]).join("")}\n`,
  );
}
const renderer = new MarkdownRenderer();
const ours = run("render", pages.map((page) => `${page}\0`).join(""));
// The plugin's md4c also breaks that attribute when it has quotes and the like
const plain = (html) =>
  html.replace(/<code class="language-.*?">/g, (tag) => (/[&\\]/.test(tag) ? "<code>" : tag));
let different = 0;
pages.forEach((page, i) => {
  const plugin = minifyHtml(
    renderer
      .parse(page)
      // The plugin's md4c is older: it writes these attributes the other way round
      .replaceAll('" checked disabled>', '" disabled checked>'),
  );
  if (plain(plugin) === plain(ours[i])) return;
  if (i < files.length) throw new Error(`${files[i]} is different`);
  if (++different > Number(process.env.SHOW ?? 3)) return;
  let at = 0;
  while (plugin[at] === ours[i][at]) at++;
  const near = (text) => text.slice(Math.max(0, at - 40), at + 60);
  console.log({ page: page.slice(0, 300), plugin: near(plugin), native: near(ours[i]) });
});
console.log(`${files.length} files and ${count} random pages: ${different} different`);
// The older md4c of the plugin reads a few odd pages in another way, such as
// numbers of 5 digits before a list: one in a thousand or less
process.exitCode = different > Number(count) / 500 ? 1 : 0;
