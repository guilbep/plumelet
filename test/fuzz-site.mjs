// node test/fuzz-site.mjs [seconds] [program]: sites with random mistakes.
// `plumelet-check` has to build them, with the same pages both ways, or say what is
// wrong; a crash or a difference stops this.
import { spawnSync } from "node:child_process";
import { cpSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import sharp from "sharp";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const [seconds = 20, program = join(root, "build/plumelet-check")] = process.argv.slice(2);
const work = mkdtempSync(join(tmpdir(), "plumelet-fuzz-"));
const FILES = [
  "routes.config.json",
  "site.json",
  "src/data/fr.json",
  "src/layouts/main.html",
  "src/layouts/main.html",
  "src/layouts/main.html",
  "src/partials/header.html",
  "src/pages/index.html",
  "src/pages/about.md",
  "src/pages/about.fr.md",
  "src/assets/css/site.css",
];
const PARTS = [
  "{{ if title == 'x' }}",
  "{{ if page.section }}",
  "{{ else }}",
  "{{ end }}",
  "{{ if page.key == 'about' }} a=\"1\"{{ end }}",
  "{{ each l in languages }}",
  "{{ each p in pages x }}",
  "{{ raw body }}",
  "{{ raw toc }}",
  "{{ toc }}",
  "{{ if toc }}",
  "{{ nav.tab }}",
  "{{ if nav.next.path }}",
  '<a href="{{ nav.previous.path }}">',
  "{{ each t in tabs }}{{ t.path }}{{ end }}",
  "{{ each i in menu }}",
  "{{ if i.section == nav.section }}",
  '!!! note "a"\n\n    ',
  "??? b\n",
  "> [!TIP]\n> ",
  "    ",
  "```\n",
  "## é `x`\n",
  '"pages":[',
  '"section":"x",',
  '"search":true,',
  '"highlight":true,',
  '"folders":true,',
  '"redirects":{"/a":"/b"},',
  '```js\nif "a\\" 1.2 // x\n```\n',
  "```bash\n",
  "```yaml\n- a: b # c\n```\n",
  "```html\n<a b='c'>\n```\n",
  '"""',
  "/*",
  "{{ title }}",
  "{{ page.path }}",
  "{{ here fr }}",
  "{{ page.nothing }}",
  "{{ include header }}",
  "{{ t a.b c='d' }}",
  "{{",
  "}}",
  "{",
  "}",
  "[",
  "]",
  ",",
  ":",
  '"',
  "'",
  "\n",
  "  ",
  " ",
  "<",
  ">",
  "<b>",
  "</b>",
  "<pre>",
  "</pre>",
  "<!--",
  "-->",
  "<title>",
  "</title>",
  '<a href="',
  '">',
  '<a href="{{ page.path }}">',
  '<img src="a.png">',
  '<img src="{{ asset /assets/images/wide.png }}" srcset="{{ srcset /assets/images/wide.png }}">',
  "![w](/assets/images/wide.png)",
  "[![w](/assets/images/wide.png 'a > b')](about.md)",
  '<img alt=\'"\' src="/assets/images/wide.webp" width=3>',
  '"imageDimensions":true,',
  '"imageWidth":500,',
  'href="x y"',
  'src="',
  "=",
  "---\n",
  "title: x\n",
  "---\na:\n  b: c\n  d:\n  - e: 1\n---\n",
  "a:\n  - b\n",
  "a: [b, {c: d}]\n",
  "a: |\n  b\n",
  "{{ page.a.b }}",
  "{{ if page.a }}",
  "```mermaid\ngraph LR\nsubgraph a [b]\nc --> d\nend\na --> e\n```\n",
  "```vue\n<script>\nif (1) {}\n</script>\n<p :a='b'>{{ c }}</p>\n```\n",
  "title:  a  b \n",
  "layout: none\n",
  "\\",
  "\\u12",
  "\u0002",
  "é",
  "\0",
  "# a\n",
  "- b\n",
  "../",
  "%",
  "/en",
  "null",
  "0",
];
const random = (n) => Math.floor(Math.random() * n);
const original = {};
const dir = join(work, "site");
cpSync(join(root, "starter"), dir, { recursive: true });
// With smaller sizes
mkdirSync(join(dir, "src/assets/images"), { recursive: true });
writeFileSync(
  join(dir, "src/assets/images/wide.png"),
  await sharp(
    Buffer.from({ length: 900 * 40 }, (_, i) => (i % 900) / 5 + (i % 37)),
    {
      raw: { width: 900, height: 40, channels: 1 },
    },
  )
    .png()
    .toBuffer(),
);
for (const name of FILES) original[name] = readFileSync(join(dir, name), "utf8");

const stop = Date.now() + seconds * 1000;
let built = 0;
let refused = 0;
while (Date.now() < stop) {
  const changed = {};
  for (let i = 1 + random(4); i > 0; i--) {
    const name = FILES[random(FILES.length)];
    const text = changed[name] ?? original[name];
    const at = random(text.length);
    const insert = Array.from({ length: random(4) }, () => PARTS[random(PARTS.length)]).join("");
    changed[name] = text.slice(0, at) + insert + text.slice(at + (random(3) ? 0 : random(40)));
  }
  if (!random(4)) changed[FILES[random(FILES.length)]] = "";
  for (const name of FILES) writeFileSync(join(dir, name), changed[name] ?? original[name]);
  const { status, signal, stderr } = spawnSync(program, [dir, "--all"], {
    encoding: "utf8",
    timeout: 10000,
  });
  if (signal || (status !== 0 && !stderr.startsWith("error: ")) || /the plan gives/.test(stderr)) {
    console.log(JSON.stringify(changed, null, 1));
    console.log(signal ?? status, stderr.slice(0, 3000));
    process.exit(1);
  }
  if (status) refused++;
  else built++;
}
console.log(`${built} sites built, ${refused} refused with a message, no crash, no difference`);
rmSync(work, { recursive: true });
