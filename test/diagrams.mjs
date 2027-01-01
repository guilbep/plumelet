// node test/diagrams.mjs [seconds]: random flowcharts. None may crash the program; in
// those that are drawn all is there, boxes are apart, and all is on the picture. What is
// not drawn stays the code it was.
import { spawnSync } from "node:child_process";
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const program = process.env.PLUMELET ?? join(root, "build/plumelet-check");
const work = mkdtempSync(join(tmpdir(), "plumelet-diagrams-"));
for (const folder of ["src/pages", "src/layouts", "src/data"])
  mkdirSync(join(work, folder), { recursive: true });
writeFileSync(join(work, "src/data/en.json"), "{}");
writeFileSync(join(work, "src/layouts/main.html"), "{{ raw body }}");
writeFileSync(
  join(work, "routes.config.json"),
  JSON.stringify({ basePath: { en: "" }, routes: [] }),
);
writeFileSync(
  join(work, "site.json"),
  '{"diagrams":true,"search":true,"redirect":false,"sitemaps":false}',
);

let seed = Number(process.env.SEED ?? Date.now() % 1e9) + 1;
console.log(`seed ${seed - 1}`);
const random = (n) => (seed = (seed * 48271) % 2147483647) % n;
const one = (list) => list[random(list.length)];
const SHAPES = "[ ]|( )|([ ])|[[ ]]|[( )]|(( ))|{ }|{{ }}|[/ /]|[\\ \\]|[/ \\]|[\\ /]".split("|");
const WORDS = "a Été deploy review 🟢 longer-word “q” & it's 12 <br/> <br> x 日本語 status".split(
  " ",
);
const LINES = ["-->", "---", "-.->", "==>", "--->", "<-->", "--x ", "--o ", "-.-", "==="];
const JUNK =
  '[ ] ( ) { } | " -- --> -.-> == & ; : ::: % # < > end style A classDef x fill:#fff subgraph subgraph end \nsubgraph\x20n1 \nend\n ` \\ 🟢 \n'.split(
    " ",
  );
const words = (n) => Array.from({ length: 1 + random(n) }, () => one(WORDS)).join(" ");

// A right one, with what it has to show
const right = () => {
  const count = 1 + random(random(8) ? 9 : 40);
  const nodes = Array.from({ length: count }, (_, i) => ({ id: `n${i}`, text: words(6) }));
  const lines = [`${one(["graph", "flowchart"])} ${one(["TD", "TB", "BT", "LR", "RL"])}`];
  const isPlain = !random(2); // boxes alone: then it is known which is which
  const groups = [];
  const write = (from, to, depth) => {
    for (let i = from; i < to; i++) {
      if (depth < 4 && groups.length < 12 && !random(4)) {
        const end = i + 1 + random(to - i);
        const group = { id: `g${groups.length}`, text: words(5), from: i, to: end };
        groups.push(group);
        lines.push(`  subgraph ${group.id} ["${group.text}"]`);
        if (!random(4)) lines.push("  direction LR");
        write(i, end, depth + 1);
        lines.push("  end");
        i = end - 1;
        continue;
      }
      const [open, close] = isPlain ? ["[", "]"] : one(SHAPES).split(" ");
      lines.push(`  ${nodes[i].id}${open}"${nodes[i].text}"${close}`);
    }
  };
  write(0, count, random(2) ? 9 : 0);
  // Links of groups, and then all others the same way: no circle
  const isForward = groups.length > 1 && !random(2);
  let links = 0;
  const texts = [];
  for (let i = random(count * 2); i-- && count > 1;) {
    const first = random(count);
    const second = (first + 1 + random(count - 1)) % count;
    const [a, b] = isForward && first > second ? [second, first] : [first, second];
    const text = random(3) ? "" : words(3);
    if (text) texts.push(text);
    lines.push(`  n${a} ${one(LINES)}${text && `|${text}|`} n${b}`);
    links++;
  }
  for (let i = isForward ? random(5) : 0; i--;) {
    const [a, b] = [
      one(groups),
      random(3) ? one(groups) : { id: `n${count - 1}`, from: count - 1 },
    ];
    if (a.to > b.from) continue;
    lines.push(`  ${a.id} ${one(LINES)} ${b.id}`);
    links++;
  }
  if (groups.length && !random(3)) lines.push("  style g0 fill:#eef,stroke:#00f");
  if (!random(3)) lines.push("  classDef hot fill:#f00,color:#fff", "  class n0 hot");
  if (!random(3)) lines.push("  style n0 stroke:#00f,stroke-width:3px");
  return { code: lines.join("\n"), nodes, links, texts, groups, isPlain };
};
const wrong = () => {
  let code = random(2) ? right().code : "graph TD\n";
  for (let i = random(12); i--;) {
    const at = random(code.length + 1);
    code = code.slice(0, at) + one(JUNK) + code.slice(at + random(4));
  }
  return { code: code.toWellFormed().replaceAll("```", "") };
};

const PER_BUILD = 300;
const plain = (html) =>
  html
    .replace(/<[^>]*>/g, "")
    .replace(/&lt;/g, "<")
    .replace(/&gt;/g, ">")
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'")
    .replace(/&amp;/g, "&");
const squeeze = (text) => text.replace(/<br\/?>/g, "").replace(/\s+/g, "");
const stop = (message, code, html) => {
  console.error(`${message}\n${code}\n${html ?? ""}`);
  process.exit(1);
};
const boxes = (html) => {
  const shapes = /<g fill-opacity[^]*?<\/g>/.exec(html)[0].matchAll(/<(rect|circle|path)([^>]*)>/g);
  const found = [];
  for (const [, kind, rest] of shapes) {
    const at = (name) => Number(new RegExp(` ${name}="([^"]*)"`).exec(rest)?.[1]);
    if (kind === "rect") {
      found.push([at("x"), at("y"), at("x") + at("width"), at("y") + at("height")]);
    } else if (kind === "circle") {
      found.push([at("cx") - at("r"), at("cy") - at("r"), at("cx") + at("r"), at("cy") + at("r")]);
    } else if (rest.includes("A") || /V/.test(rest)) {
      continue; // a cylinder, or the lines in a double box
    } else {
      const points = / d="([^"]*)"/
        .exec(rest)[1]
        .match(/-?[\d.]+/g)
        .map(Number);
      const xs = points.filter((_, i) => i % 2 === 0);
      const ys = points.filter((_, i) => i % 2);
      found.push([Math.min(...xs), Math.min(...ys), Math.max(...xs), Math.max(...ys)]);
    }
  }
  return found;
};

const end = Date.now() + 1000 * Number(process.argv[2] ?? 10);
let drawn = 0;
let left = 0;
let totalGroups = 0;
do {
  const all = Array.from({ length: PER_BUILD }, (_, i) => (i % 2 ? right() : wrong()));
  all.forEach(({ code }, i) =>
    writeFileSync(
      join(work, `src/pages/p${i}.md`),
      `[a](/p1)\n\n\`\`\`mermaid\n${code}\n\`\`\`\n\n[b](/p2)\n`,
    ),
  );
  const { status, stdout, stderr } = spawnSync(program, [work, "--all"], { encoding: "utf8" });
  if (status !== 0) stop(`failed: ${stdout}${stderr}`, work);
  all.forEach(({ code, nodes, links, texts, groups, isPlain }, i) => {
    const html = readFileSync(join(work, `dist/p${i}.html`), "utf8");
    if (
      !html.startsWith('<p><a href="/p1">a</a></p>') ||
      !html.endsWith('<p><a href="/p2">b</a></p>')
    )
      stop("the text around it is different", code, html);
    if (!html.includes('<div class="diagram"')) {
      if (nodes) stop("not drawn", code, html);
      left++;
      const text = plain(/<pre>[^]*<\/pre>/.exec(html)?.[0] ?? "");
      if (text.trim() !== code.trim() && !code.includes("`"))
        stop("the code is different", code, text);
      return;
    }
    drawn++;
    if (/NaN|-?\d{6}|undefined/.test(html)) stop("odd numbers", code, html);
    const [, width, height] = /viewBox="0 0 (\d+) (\d+)"/.exec(html).map(Number);
    const found = boxes(html);
    found.forEach((a, i) => {
      if (a[0] < 0 || a[1] < 0 || a[2] > width || a[3] > height)
        stop("out of the picture", code, html);
      for (const b of found.slice(0, i))
        if (a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3])
          stop(`on each other: ${a} and ${b}`, code, html);
    });
    // Groups have what is in them, and nothing else
    const sides = (
      /<g class="subgraphs"[^]*?<\/g>/.exec(html)?.[0].match(/<rect[^>]*>/g) ?? []
    ).map((rect) => {
      const at = (name) => Number(new RegExp(` ${name}="([^"]*)"`).exec(rect)[1]);
      return [at("x"), at("y"), at("x") + at("width"), at("y") + at("height")];
    });
    const isInside = (a, b) => a[0] >= b[0] && a[1] >= b[1] && a[2] <= b[2] && a[3] <= b[3];
    const isApart = (a, b) => a[0] >= b[2] || b[0] >= a[2] || a[1] >= b[3] || b[1] >= a[3];
    sides.forEach((a, i) => {
      if (!isInside(a, [0, 0, width, height])) stop("a group out of the picture", code, html);
      for (const b of [...found, ...sides.slice(i + 1)])
        if (!isInside(b, a) && !isApart(a, b)) stop(`group ${i} cuts ${b}`, code, html);
    });
    if (!nodes) return;
    if (width > 400 * (nodes.length + 8)) stop("far too wide", code, html);
    if (sides.length !== groups.length) stop("a group is missing", code, html);
    groups.forEach((group, i) => {
      const has = ({ from, to }) => from >= group.from && to <= group.to;
      groups.slice(i + 1).forEach((inner, k) => {
        if (isInside(sides[i + 1 + k], sides[i]) !== has(inner))
          stop(`group ${i} and another`, code, html);
      });
      if (!isPlain) return;
      found.forEach((box, k) => {
        if (isInside(box, sides[i]) !== has({ from: k, to: k + 1 }))
          stop(`n${k} and group ${i}`, code, html);
      });
    });
    totalGroups += groups.length;
    const lines = /<g fill="none"[^]*?<\/g>/.exec(html)?.[0] ?? "";
    if ((lines.match(/<path d="M[^"z]*C?[^"z]*"(?: stroke-[^>]*)?\/>/g) ?? []).length < links)
      stop("a link is missing", code, html);
    const shown = squeeze(plain(html.replace(/^.*?<svg/, "<svg").replace(/<p>.*$/, "")));
    for (const text of [...nodes, ...groups].map((node) => node.text).concat(texts))
      if (!shown.includes(squeeze(text))) stop(`missing: ${text}`, code, html);
  });
} while (Date.now() < end);
rmSync(work, { recursive: true });
console.log(
  `${drawn} diagrams drawn, with ${totalGroups} groups, ${left} left as code: all is there, and apart`,
);
