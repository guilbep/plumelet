// node test/fuzz-dev.mjs [seconds] [program]: random changes to a site while
// `plumelet dev` runs, which then has what a new build of the same files makes.
import { spawn, spawnSync } from "node:child_process";
import * as fs from "node:fs";
import { get } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";

const [seconds = 20, name = process.env.PLUMELET ?? "build/plumelet"] = process.argv.slice(2);
const program = resolve(name);
const work = fs.mkdtempSync(join(tmpdir(), "plumelet-dev-"));
const site = join(work, "site"),
  other = join(work, "other");
const random = (n) => Math.floor(Math.random() * n);
const one = (list) => list[random(list.length)];
const wait = (ms) => new Promise((done) => setTimeout(done, ms));
const pause = (ms) => {
  for (const end = performance.now() + ms; performance.now() < end;);
};
const write = (path, text) => {
  fs.mkdirSync(dirname(join(site, path)), { recursive: true });
  // Some save in two steps, and a build may come in between
  const file = fs.openSync(join(site, path), "w");
  if (!random(3)) pause(Math.random() * 4);
  fs.writeSync(file, text);
  fs.closeSync(file);
};
const all = (dir) =>
  fs
    .readdirSync(dir, { recursive: true, withFileTypes: true })
    .filter((entry) => !entry.isDirectory())
    .map((entry) => join(entry.parentPath, entry.name).slice(dir.length + 1))
    .sort();

// macOS looks four times a second
const QUIET =
  process.platform === "darwin" || name.includes("poll") ? 600 : name.includes("check") ? 200 : 50;

let count = 0;
const text = () =>
  one([
    () => `${one(["", "---\norder: 1\n---\n"])}# Title ${++count}\n\n[a](a.md) [b](/b/c)\n`,
    () => `[f](/${file()}) ![g](/${file()}) ${++count}\n`,
    () =>
      `---\ntitle: T${++count}\ndate: 20${10 + random(80)}\nlayout: ${one(["main", "list"])}\n---\ntext\n`,
  ])();
const file = () => `${one(["", "blog/"])}${one(["f", "g", "h"])}.${one(["pdf", "svg"])}`;
const page = () => `${one(["", "blog/", "blog/deep/", "b/"])}${one(["a", "b", "c", "d"])}`;
const CHANGES = {
  // Next to pages: online when one has it
  file: () => write(`src/pages/${file()}`, `${random(5)}`),
  page: () => write(`src/pages/${page()}.md`, text()),
  template: () =>
    write(
      `src/pages/t/${one(["x", "y"])}.html`,
      `{{ layout main }}{{ title = t k${random(4)} }}${++count}{{ each p in pages blog }}{{ p.title }},{{ end }}`,
    ),
  // As editors do that write another file first
  renamed: () => {
    write("src/pages/blog/.a.tmp", text());
    fs.renameSync(join(site, "src/pages/blog/.a.tmp"), join(site, "src/pages/blog/a.md"));
  },
  old: () => {
    write("old.md", text());
    fs.utimesSync(join(site, "old.md"), 1e9, 1e9 + random(1e6));
    fs.renameSync(join(site, "old.md"), join(site, "src/pages/a.md"));
  },
  move: () => {
    const from = one(all(join(site, "src/pages")).filter((file) => file.endsWith(".md")));
    const to = join(site, "src/pages", `${page()}.md`);
    fs.mkdirSync(dirname(to), { recursive: true });
    fs.renameSync(join(site, "src/pages", from), to);
  },
  remove: () => {
    // Layouts need the template
    const files = all(join(site, "src/pages")).filter((path) => !path.startsWith("tags"));
    if (files.length > 4) fs.rmSync(join(site, "src/pages", one(files)));
  },
  removeFolder: () =>
    fs.rmSync(join(site, "src/pages/blog/deep"), { recursive: true, force: true }),
  moveFolder: () => {
    const [a, b] = ["src/pages/blog/deep", "src/pages/moved"].map((folder) => join(site, folder));
    if (fs.existsSync(a) && !fs.existsSync(b)) fs.renameSync(a, b);
    else if (fs.existsSync(b) && !fs.existsSync(a)) fs.renameSync(b, a);
  },
  layout: () =>
    write(
      "src/layouts/main.html",
      `<title>{{ title }}</title>${++count}{{ each m in menu }}{{ m.title }} {{ end }}{{ raw body }}${random(2) ? '<img src="/f.svg">' : ""}`,
    ),
  tag: () =>
    write(
      `src/pages/${page()}.md`,
      `---\ntags: [${one(["x", "Two words", "é"])}, ${one(["x", "C#"])}]\n---\n`,
    ),
  tagTemplate: () =>
    write(
      "src/pages/tags/[tag].html",
      `${++count}{{ tag }} {{ each p in tagged tag }}{{ p.title }} {{ end }}`,
    ),
  partial: () => write("src/partials/p.html", `p${++count}`),
  css: () => write("src/assets/css/site.css", `a { width: ${++count}px }`),
  language: () =>
    write("src/data/fr.json", JSON.stringify({ k0: `f${++count}`, k1: "f", k2: "f", k3: "f" })),
  config: () =>
    write("site.json", JSON.stringify({ siteUrl: `https://${++count}.example`, feeds: ["blog"] })),
  public: () => write(`public/${one(["", "f/", "g/"])}${one(["a", "b"])}.txt`, `${++count}`),
  removePublic: () => fs.rmSync(join(site, "public/f"), { recursive: true, force: true }),
  // Both files and folders, and then what they lead to changes
  link: () => {
    const path = join(site, one(["src/pages/link.md", "src/pages/blog/link.md"]));
    fs.writeFileSync(join(work, "outside.md"), text());
    if (!fs.existsSync(path)) fs.symlinkSync(join(work, "outside.md"), path);
  },
  linkFolder: () => {
    const path = join(site, "src/pages/linked");
    fs.mkdirSync(join(work, "folder"), { recursive: true });
    fs.writeFileSync(join(work, `folder/${one(["a", "b"])}.md`), text());
    if (!fs.existsSync(path)) fs.symlinkSync(join(work, "folder"), path);
    else if (!random(3)) fs.unlinkSync(path);
  },
  // Made again with the next change
  output: () => {
    try {
      fs.rmSync(join(site, "dist", one(all(join(site, "dist")))));
    } catch (error) {
      if (error.code !== "ENOENT") throw error; // a build removed it, or its folder, meanwhile
    }
  },
  outputs: () => {
    try {
      fs.rmSync(join(site, "dist/en/blog"), { recursive: true, force: true });
    } catch (error) {
      if (error.code !== "ENOTEMPTY") throw error; // a build put something there meanwhile
    }
  },
  anotherBuild: () => spawnSync(program, [site]),
};

write(
  "routes.config.json",
  '{ "basePath": { "en": "/en", "fr": "/fr" }, "routes": [{ "folder": "." }] }',
);
write("src/data/en.json", '{ "k0": "0", "k1": "1", "k2": "2", "k3": "3" }');
write(
  "src/layouts/list.html",
  "{{ feed blog }}{{ raw tags }}{{ include p }}{{ each p in pages blog }}{{ p.title }} {{ end }}{{ each t in tags }}{{ t.title }} {{ end }}{{ raw body }}",
);
for (const change of ["config", "language", "layout", "partial", "css", "tagTemplate"])
  CHANGES[change]();
for (const file of ["a", "blog/a", "blog/deep/b", "d"]) write(`src/pages/${file}.md`, text());

const server = spawn(program, ["dev", site, "--port", "0"], {
  stdio: ["ignore", "pipe", "ignore"],
});
const url = await new Promise((done) => {
  let out = "";
  server.stdout.on("data", (data) => {
    const found = /http\S+/.exec((out += data));
    if (found) done(found[0]);
  });
});
let heard = 0;
get(`${url}/.plumelet/events`, (answer) => answer.on("data", () => heard++));
await wait(100);

let builds = 0,
  bad = 0;
for (const end = Date.now() + seconds * 1000; Date.now() < end && !bad; builds++) {
  const names = Array.from({ length: 1 + random(3) }, () => one(Object.keys(CHANGES)));
  for (const name of names) {
    CHANGES[name]();
    if (random(2)) await wait(random(12));
  }
  // The last one is always heard of; then until it is quiet
  write("src/pages/z.md", `# ${++count}\n`);
  const before = heard;
  for (let i = 0; heard === before && i < 500; i++) await wait(10);
  for (let last = -1; last !== heard;) {
    last = heard;
    await wait(QUIET);
  }
  fs.rmSync(other, { recursive: true, force: true });
  fs.cpSync(site, other, {
    recursive: true,
    dereference: true,
    filter: (path) => path !== join(site, "dist") && path !== join(site, ".plumelet"),
  });
  const { status } = spawnSync(program, [other]);
  const [a, b] = [site, other].map((dir) =>
    all(join(dir, "dist")).map((file) => [file, fs.readFileSync(join(dir, "dist", file), "utf8")]),
  );
  const texts = new Map(b);
  const wrong = a.filter(([file, text]) => texts.get(file) !== text).map(([file]) => file);
  const missing = b.filter(([file]) => !a.some((x) => x[0] === file)).map(([file]) => file);
  if (status !== 0 || wrong.length || missing.length) {
    bad = 1;
    console.log({ names, status, wrong, missing, heard: heard - before });
    for (const file of wrong.slice(0, 2))
      console.log(`${file}\n  ${new Map(a).get(file)}\n  ${texts.get(file)}`);
    console.log(`see ${work}`);
  }
}
server.kill();
console.log(`${builds} times as a new build${bad ? ", but for the last" : ""}`);
if (!bad) fs.rmSync(work, { recursive: true });
process.exit(bad);
