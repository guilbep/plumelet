// node test/fuzz-build.mjs [seconds] [program]: random changes to a site with drafts
// and with files next to its pages, and then `plumelet`, at times after `plumelet
// dev`: dist/ has what a build of nothing makes, and nothing of a draft.
import { spawn, spawnSync } from "node:child_process";
import * as fs from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import sharp from "sharp";

const [seconds = 20, name = process.env.PLUMELET ?? "build/plumelet"] = process.argv.slice(2);
const program = resolve(name);
const work = fs.mkdtempSync(join(tmpdir(), "plumelet-build-"));
const [site, other] = ["site", "other"].map((folder) => join(work, folder));
const random = (n) => Math.floor(Math.random() * n);
const one = (list) => list[random(list.length)];
const write = (path, text) => {
  fs.mkdirSync(dirname(join(site, path)), { recursive: true });
  fs.writeFileSync(join(site, path), text);
};
const all = (dir) =>
  fs
    .readdirSync(dir, { recursive: true, withFileTypes: true })
    .filter((entry) => !entry.isDirectory())
    .map((entry) => join(entry.parentPath, entry.name).slice(dir.length + 1))
    .sort();

// Of these, some get smaller sizes
const pictures = await Promise.all(
  [400, 640, 1100, 1600].map((width) => {
    const data = Buffer.from(
      { length: width * 60 * 3 },
      (_, i) => ((i / 3) % width) / 7 + (i % 91),
    );
    return sharp(data, { raw: { width, height: 60, channels: 3 } })
      .jpeg()
      .toBuffer();
  }),
);
let count = 0;
// Tags, and a menu from folders, have all pages made when a title changes: then a
// list that misses it would not be found. So at times there are none, and more lists.
const hasTags = random(2) > 0;
const page = () => `${one(["", "blog/", "b/"])}${one(["a", "b", "c", "d"])}`;
const file = () => `${one(["", "blog/"])}${one(["f", "g"])}.${one(["pdf", "svg"])}`;
const image = () => `${one(["", "blog/", "assets/images/"])}${one(["h", "i"])}.jpg`;
const text = () => {
  const draft = !random(hasTags ? 3 : 12);
  const head = `---\ntitle: T${++count}\ndraft: ${draft}\n${one(["", "", `order: ${random(4)}\n`])}tags: [${Array.from({ length: random(4) }, () => one(["x", "Two words", "two words", "é", "C#", "?"])).join(", ")}]\nlayout: ${one(hasTags ? ["main", "list", "plain", "plain"] : ["main", "list", "list", "plain"])}\n---\n`;
  // A page with a link to nothing is always made again: some have only links to headings
  const links = random(2)
    ? ""
    : `[a](/${page()}.md) [f](/${file()}) ![g](/${file()}) ![h](/${image()}) `;
  const heading = () => one(["one", "two", "top"]);
  return `${head}${draft ? "SECRET " : ""}${links}[i](/${page()}.md#${heading()}) [j](#${heading()})\n${one(["", "\n# One\n\n## Two\n", "\n# Two\n"])}`;
};
const CHANGES = {
  page: () => write(`src/pages/${page()}${one(["", "", ".fr"])}.md`, text()),
  // Only the text, or only what lists show
  edit: () => {
    const files = all(join(site, "src/pages")).filter((path) => path.endsWith(".md"));
    if (!files.length) return;
    const path = `src/pages/${one(files)}`;
    const old = fs.readFileSync(join(site, path), "utf8");
    write(
      path,
      random(2) ? `${old}\nEdit ${++count}\n` : old.replace(/title: .*/, `title: T${++count}`),
    );
  },
  file: () => write(`src/pages/${file()}`, `${random(5)}`),
  image: () => {
    const path = image();
    write(`src/${path.startsWith("assets") ? "" : "pages/"}${path}`, one(pictures));
  },
  settings: () =>
    write(
      "site.json",
      `{ "search": true, "imageDimensions": ${!random(2)}, "siteUrl": "https://x.y", "feeds": [${one(["", '"blog"', '"blog", "b"'])}], "imageWidth": ${one([500, 900])} }`,
    ),
  cache: () => {
    const files = fs.existsSync(join(site, ".plumelet/cache"))
      ? all(join(site, ".plumelet/cache"))
      : [];
    if (files.length) fs.rmSync(join(site, ".plumelet/cache", one(files)));
  },
  remove: () => {
    // Layouts need the template
    const files = all(join(site, "src/pages")).filter((path) => !path.startsWith("tags"));
    if (files.length > 3) fs.rmSync(join(site, "src/pages", one(files)));
  },
  layout: () =>
    write(
      "src/layouts/main.html",
      `${++count}{{ each m in menu }}{{ m.path }};{{ end }}${hasTags ? "{{ raw tags }}" : ""}{{ raw body }}${one(["", '<img src="/f.svg">', hasTags ? "{{ each t in tags }}{{ t.path }} {{ t.count }}{{ end }}" : ""])}`,
    ),
  output: () => {
    const files = all(join(site, "dist"));
    if (files.length) fs.rmSync(join(site, "dist", one(files)));
  },
  template: () =>
    hasTags &&
    write(
      "src/pages/tags/[tag].html",
      `{{ layout ${one(["main", "plain"])} }}${++count}{{ tag }}{{ each p in tagged tag }}{{ p.title }} {{ end }}`,
    ),
  state: () =>
    fs.rmSync(join(site, ".plumelet", one(["linked", "drafts", "briefs"])), { force: true }),
  routes: () =>
    write(
      "routes.config.json",
      JSON.stringify({
        basePath: { en: "/en", fr: "/fr" },
        routes: one([
          [
            {
              section: "S",
              pages: [
                { key: "blog/a", title: "A" },
                { key: "b", title: "B" },
              ],
            },
          ],
          ...(hasTags
            ? [
                [{ folder: "." }],
                [
                  { section: "B", folder: "blog", pages: [{ key: "a", title: "A" }] },
                  { folder: "b" },
                ],
              ]
            : []),
        ]),
      }),
    ),
  nothing: () => {},
};
CHANGES.routes();
write("site.json", '{ "search": true, "siteUrl": "https://x.y", "feeds": ["blog"] }');
for (const folder of ["blog", "b"])
  fs.mkdirSync(join(site, "src/pages", folder), { recursive: true });
for (const locale of ["en", "fr"]) write(`src/data/${locale}.json`, "{}");
write("src/layouts/list.html", "{{ each p in pages blog }}{{ p.title }} {{ end }}{{ raw body }}");
// Pages with this one stay when others change
write("src/layouts/plain.html", "{{ raw body }}");
CHANGES.layout();
CHANGES.template();
for (const path of ["a", "blog/a"]) write(`src/pages/${path}.md`, text());

const dev = async () => {
  const server = spawn(program, ["dev", site, "--port", "0"], {
    stdio: ["ignore", "pipe", "ignore"],
  });
  await new Promise((done) => server.stdout.on("data", (data) => /http/.test(data) && done()));
  const ended = new Promise((done) => server.on("exit", done));
  server.kill();
  await ended;
};
let builds = 0,
  bad = 0;
for (const end = Date.now() + seconds * 1000; Date.now() < end && !bad; builds++) {
  const names = Array.from({ length: 1 + random(3) }, () =>
    one(hasTags || random(2) ? Object.keys(CHANGES) : ["edit"]),
  );
  const isDev = builds > 0 && !random(3);
  if (builds) for (const change of names) CHANGES[change]();
  if (isDev) await dev();
  if (isDev && random(2)) CHANGES[(names[names.length] = one(Object.keys(CHANGES)))]();
  const { status, stderr, stdout } = spawnSync(program, [site], { encoding: "utf8" });
  fs.rmSync(other, { recursive: true, force: true });
  fs.cpSync(site, other, {
    recursive: true,
    filter: (path) => path !== join(site, "dist") && path !== join(site, ".plumelet"),
  });
  const told = spawnSync(program, [other], { encoding: "utf8" }).stdout;
  // The same headings are missing, in whichever build the page was made
  const [here, there] = [stdout, told].map((out) =>
    (out.match(/^.* has no #.*$|^ .* and \d+ more$|^ .*the tags? .*$/gm) ?? []).sort().join("\n"),
  );
  const [a, b] = [site, other].map((dir) =>
    all(join(dir, "dist")).map((path) => [path, fs.readFileSync(join(dir, "dist", path), "utf8")]),
  );
  const secret = b.concat(a).filter(([, content]) => content.includes("SECRET"));
  if (status !== 0 || secret.length || here !== there || JSON.stringify(a) !== JSON.stringify(b)) {
    bad = 1;
    const [x, y] = [a, b].map((list) => new Set(list.map((entry) => entry.join("\n"))));
    console.log({ names, isDev, status, stderr, secret, here, there });
    console.log("here", [...x].filter((entry) => !y.has(entry)).slice(0, 3));
    console.log("new", [...y].filter((entry) => !x.has(entry)).slice(0, 3));
    console.log(`see ${work}`);
  }
}
console.log(`${builds} builds as of nothing${bad ? ", but for the last" : ""}`);
if (!bad) fs.rmSync(work, { recursive: true });
process.exit(bad);
