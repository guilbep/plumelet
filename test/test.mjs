// node test/test.mjs [program]: Plumelet makes what the plugin
// makes, and rebuilds what it has to.
import assert from "node:assert/strict";
import { spawn, spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import {
  chmodSync,
  copyFileSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  symlinkSync,
  utimesSync,
  writeFileSync,
} from "node:fs";
import { request } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { after, test } from "node:test";
import { fileURLToPath } from "node:url";
import sharp from "sharp";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const plugin = join(root, "node_modules/vite-ssr-i18n-basic");
const program = resolve(process.env.PLUMELET ?? join(root, "build/plumelet"));
const work = mkdtempSync(join(tmpdir(), "plumelet-site-"));
after(() => rmSync(work, { recursive: true }));

// A file of the same instant as its output counts as newer (clocks of file
// systems tick every 4 ms or so): these tests edit faster than that
const tick = () => Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 20);
const put = (dir, files) => {
  tick();
  for (const [name, text] of Object.entries(files)) {
    mkdirSync(dirname(join(dir, name)), { recursive: true });
    writeFileSync(join(dir, name), text);
  }
  tick();
};
const build = (dir, ...args) => {
  const { status, stdout, stderr } = spawnSync(program, [dir, ...args], { encoding: "utf8" });
  return { status, out: stdout + stderr };
};
const files = (dir) =>
  readdirSync(dir, { recursive: true, withFileTypes: true })
    .filter((entry) => entry.isFile())
    .map((entry) => join(entry.parentPath, entry.name).slice(dir.length + 1))
    .sort();

// A small XML reader that is strict: what it does not know is an error
const xml = (text) => {
  const open = [{}];
  const unescape = (part) =>
    part.replace(
      /&(\w*);?|</g,
      (all, name) =>
        ({ "&amp;": "&", "&lt;": "<", "&gt;": ">", "&quot;": '"' })[all] ??
        assert.fail(`${all} in XML: ${name}`),
    );
  const names = [];
  let value = "";
  for (const [, tag, chars] of text
    .replace(/^<\?xml[^>]*\?>\n/, "")
    .matchAll(/<([^<>]*)>|([^<]+|<)/g)) {
    if (chars !== undefined) value += unescape(chars);
    else if (tag.startsWith("/")) {
      const [name, inner] = [names.pop(), open.pop()];
      assert.equal(tag, `/${name}`);
      const to = open.at(-1);
      const is = Object.keys(inner).length ? inner : value;
      to[name] = name in to ? [to[name], is].flat() : is;
      value = "";
    } else if (tag.endsWith("/"))
      open.at(-1)[tag.split(" ")[0]] = unescape(/ href="([^"]*)"/.exec(tag)[1]);
    else {
      names.push(tag.split(" ")[0]);
      open.push({});
      value = "";
    }
  }
  assert.equal(names.length, 0);
  return open[0].rss.channel;
};

let sites = 0;
const site = (extra) => {
  const dir = join(work, `site${sites++}`);
  put(dir, {
    "routes.config.json": JSON.stringify({
      basePath: { en: "/en", fr: "/fr" },
      routes: [
        {
          key: "about",
          path: { en: "/about", fr: "/a-propos" },
          title: { en: "About", fr: "À propos" },
        },
      ],
    }),
    "site.json": JSON.stringify({ siteUrl: "https://example.com" }),
    "src/data/en.json": JSON.stringify({ hello: "Hello {{name}}", only: "English" }),
    "src/data/fr.json": JSON.stringify({ hello: "Bonjour {{name}}" }),
    "src/layouts/main.html": "<title>{{ title }}</title>{{ raw body }}",
    "src/pages/about.md": "# About\n",
    ...extra,
  });
  const page = (name) => readFileSync(join(dir, "dist", name), "utf8");
  return { dir, page, edit: (changes) => put(dir, changes) };
};
const made = ({ out }) => Number(/(\d+) pages made/.exec(out)?.[1]);

test("the starter is byte for byte the plugin's", () => {
  const reference = join(work, "reference");
  cpSync(join(plugin, "create/template"), reference, { recursive: true });
  mkdirSync(join(reference, "node_modules"));
  symlinkSync(plugin, join(reference, "node_modules/vite-ssr-i18n-basic"));
  symlinkSync(join(root, "node_modules/vite"), join(reference, "node_modules/vite"));
  // The plugin's has nothing about images yet
  const css = "src/assets/css/site.css";
  const styles = readFileSync(join(root, "starter", css), "utf8");
  assert.equal(
    styles.replace("img {\n  max-width: 100%;\n  height: auto;\n}\n\n", ""),
    readFileSync(join(reference, css), "utf8"),
  );
  writeFileSync(join(reference, css), styles);
  const made = spawnSync(process.execPath, [join(plugin, "create/index.js"), "build"], {
    cwd: reference,
    encoding: "utf8",
  });
  assert.equal(made.status, 0, made.stderr);

  const dir = join(work, "starter");
  cpSync(join(root, "starter"), dir, { recursive: true });
  assert.equal(build(dir).status, 0);
  assert.deepEqual(files(join(dir, "dist")), files(join(reference, "dist")));
  for (const name of files(join(dir, "dist"))) {
    assert.equal(
      readFileSync(join(dir, "dist", name), "utf8"),
      readFileSync(join(reference, "dist", name), "utf8"),
      name,
    );
  }
});

test("makes only the pages that changed", () => {
  const { dir, page, edit } = site({ "src/pages/other.md": "# Other\n" });
  assert.equal(made(build(dir)), 4);
  assert.equal(made(build(dir)), 0);
  edit({ "src/pages/other.md": "# Changed\n" });
  assert.equal(made(build(dir)), 2);
  assert.match(page("en/other.html"), /Changed/);
  edit({ "src/layouts/main.html": "<b>{{ title }}</b>" });
  assert.equal(made(build(dir)), 4);
  assert.equal(page("fr/a-propos.html"), "<b>About</b>");
});

test("a file with an old date counts as changed, and so does one that is gone", () => {
  const { dir, page, edit } = site({
    "src/partials/top.html": "<i>one</i>",
    "src/layouts/main.html":
      "{{ asset /assets/styles/site.css }} {{ include top }}{{ raw body }}{{ t hello name='you' }}",
    "src/assets/css/site.css": "a { top: 1px }",
    "src/pages/other.md": "# Other\n",
    "public/note.txt": "one",
  });
  const old = (name, text) => {
    edit({ [name]: text });
    utimesSync(join(dir, name), 1e9, 1e9);
  };
  assert.equal(made(build(dir)), 4);
  assert.equal(made(build(dir)), 0);
  old("src/pages/other.md", "# Older\n");
  assert.equal(made(build(dir)), 2);
  assert.match(page("en/other.html"), /Older/);
  old("src/partials/top.html", "<i>two</i>");
  assert.equal(made(build(dir)), 4);
  assert.match(page("en/about.html"), /two/);
  old("public/note.txt", "two");
  assert.equal(made(build(dir)), 0);
  assert.equal(page("note.txt"), "two");
  const style = page("en/about.html").split(" ")[0];
  old("src/assets/css/site.css", "a { top: 2px }");
  assert.equal(made(build(dir)), 4);
  assert.notEqual(page("en/about.html").split(" ")[0], style);
  assert.equal(made(build(dir)), 0);
  old("src/data/fr.json", '{ "hello": "Salut {{name}}", "only": "x" }');
  assert.equal(made(build(dir)), 2, "only the pages in French");
  assert.match(page("fr/a-propos.html"), /Salut you/);
  old("src/data/en.json", '{ "hello": "Hi {{name}}", "only": "x" }');
  assert.equal(made(build(dir)), 4, "its texts stand in for others");
  rmSync(join(dir, "src/partials/top.html"));
  assert.match(build(dir).out, /there is no src\/partials\/top.html/);
});

test("old stylesheets and scripts go, and those that did not change are not read", () => {
  const { dir, page, edit } = site({
    "src/assets/css/site.css": "a { top: 1px }",
    "src/assets/js/a.js": "let a = 1;",
    "src/assets/markdown/a.md": "# A\n",
    "src/layouts/main.html": "{{ raw inline /assets/styles/site.css }}|{{ asset /assets/js/a.js }}",
  });
  const assets = () =>
    files(join(dir, "dist/assets")).map((name) => name.replace(/\.\w{8}\./, ".#."));
  const all = ["js/a.#.js", "markdown/a.#.md", "styles/site.#.css"];
  build(dir);
  assert.deepEqual(assets(), all);
  const manifest = page("asset-manifest.json");
  edit({ "src/pages/about.md": "# Again\n" });
  assert.equal(made(build(dir)), 2);
  assert.match(page("en/about.html"), /^a\s*{top:1px}\|\/assets\/js\/a/);
  assert.equal(page("asset-manifest.json"), manifest);
  edit({ "src/assets/css/site.css": "a { top: 2px }", "src/assets/js/a.js": "let a = 2;" });
  build(dir);
  assert.deepEqual(assets(), all);
  rmSync(join(dir, "src/assets/js/a.js"));
  edit({ "src/layouts/main.html": "{{ raw body }}" });
  build(dir);
  assert.deepEqual(assets(), all.slice(1));
  rmSync(join(dir, "dist/assets/styles"), { recursive: true });
  build(dir);
  assert.deepEqual(assets(), all.slice(1));
});

test("a stylesheet may import one from elsewhere", () => {
  const { dir, page, edit } = site({
    "src/assets/css/site.css": '@import "../../other/base.css";\n',
    "src/other/base.css": "a { top: 1px }",
    "src/layouts/main.html": "{{ raw inline /assets/styles/site.css }}",
  });
  build(dir);
  edit({ "src/other/base.css": "a { top: 2px }" });
  build(dir);
  assert.match(page("en/about.html"), /2px/);
});

test("a list stays one list after two empty lines, wherever it is in the page", () => {
  // md4c took the place of a line in the page for a kind of block
  const { dir, page } = site({ "src/pages/about.md": "  - one\n\n\n    two <i>c</i>\n" });
  assert.equal(build(dir).status, 0);
  assert.match(page("en/about.html"), /<ul> <li><p>one<\/p> <p>two <i>c<\/i><\/p> <\/li> <\/ul>/);
});

test("addresses in a text end where md4c ends them", () => {
  const { dir, page } = site({
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/about.md":
      "http://a.b.(\n\nhttps://a.b/c?d=e&f. (http://a.b)\n\nhttp://a.b?c&amp;d\n",
  });
  assert.equal(build(dir).status, 0);
  const link = (to) => `<a href="${to}">${to}</a>`;
  assert.equal(
    page("en/about.html"),
    `<p>http://a.b.(</p> <p>${link("https://a.b/c?d=e&amp;f")}. (${link("http://a.b")})</p> <p>${link("http://a.b?c&amp;amp")}d</p>`,
  );
});

test("a partial at a place in the body, the section, and \\u in JSON", () => {
  const { dir, page } = site({
    "src/data/en.json":
      '{"fox":"\\u00e9 \\ud83e\\udd8a \\u20ac \\u0041\\n\\t\\/","names":{"en":"English","fr":"French"},"list":["a","b"]}',
    "src/partials/box.html": "<b>{{ t list.1 }}</b>",
    "src/layouts/main.html":
      "{{ body with box at '[here]' }}|{{ t fox }}|{{ page.section }}|{{ each l in languages }}{{ t names.[l] }},{{ end }}",
    "src/pages/about.md": "before [here] after\n",
    "src/pages/guide/one.md": "no place\n",
  });
  const { status, out } = build(dir);
  assert.equal(status, 0, out);
  assert.equal(
    page("en/about.html"),
    "<p>before <b>b</b> after</p> |é 🦊 € A /|about|English,French,",
  );
  assert.match(page("en/guide/one.html"), /^<p>no place<\/p> \|.*\|guide\|/);
});

test("drafts are not in a build, and nothing there tells of them", async () => {
  const draft = "---\ntitle: Hidden thing\ndraft: true\n---\nsecret ![s](s.svg)\n";
  const { dir, page, edit } = site({
    "site.json": '{ "siteUrl": "https://a.b", "search": true }',
    "routes.config.json": JSON.stringify({
      basePath: { en: "/en", fr: "/fr" },
      routes: [
        { section: "S", pages: [{ key: "blog/one", title: "Hidden thing" }, { key: "about" }] },
      ],
    }),
    "src/layouts/main.html":
      "{{ each p in pages blog }}{{ p.title }};{{ end }}{{ each m in menu }}{{ m.title }};{{ end }}{{ raw body }}",
    "src/pages/about.md": "# About\n",
    "src/pages/blog/one.md": draft,
    "src/pages/blog/two.md": "---\ntitle: Two\ndraft: false\n---\ntext\n",
    "src/pages/blog/two.fr.md": draft,
    "src/pages/blog/s.svg": "<svg>secret</svg>",
  });
  const hidden = () =>
    files(join(dir, "dist")).filter((name) => /hidden|secret|blog\/one/i.test(name + page(name)));
  const first = build(dir);
  assert.equal(first.status, 0, first.out);
  assert.match(first.out, /^2 drafts are left out/m);
  assert.deepEqual(hidden(), []);
  assert.match(page("en/about.html"), /^Two;/);
  assert.match(page("fr/blog/two.html"), /text/, "the other language stands in");
  assert.match(build(dir).out, /^0 pages made/m);
  // It can be seen while it is written
  const server = spawn(program, ["dev", dir, "--port", "0"]);
  const url = await new Promise((done) => {
    server.stdout.on("data", (data) => /http:\S+/.test(data) && done(/http:\S+/.exec(data)[0]));
  });
  assert.match(await (await fetch(`${url}/en/blog/one`)).text(), /secret/);
  const ended = new Promise((done) => server.on("exit", done));
  server.kill();
  await ended;
  assert.notDeepEqual(hidden(), []);
  // And is gone with the next build, which changed nothing
  assert.match(build(dir).out, /removed dist\/en\/blog\/one.html/);
  assert.deepEqual(hidden(), []);
  // Who links to it is told
  edit({ "src/pages/about.md": "[one](blog/one.md)\n" });
  assert.match(build(dir).out, /blog\/one.* does not exist: linked from about.md/);
  edit({ "src/pages/blog/one.md": draft.replace("true", "false") });
  assert.match(build(dir).out, /^1 draft is left out/m);
  assert.match(page("en/blog/one.html"), /secret/);
  edit({ "src/pages/blog/one.md": draft, "src/pages/about.md": "# About\n" });
  build(dir);
  assert.deepEqual(hidden(), []);
});

test("of the files next to pages, only those that a page has go online", () => {
  const { dir, page, edit } = site({
    "src/layouts/main.html": '{{ raw body }}<img src="/logo.svg">',
    "src/layouts/other.html": "{{ raw body }}{{ raw inline /pages/in.svg }}",
    "src/pages/logo.svg": "<svg>logo</svg>",
    "src/pages/in.svg": "<svg>inline</svg>",
    "src/pages/private.pdf": "private",
    "src/pages/a/my file (1) & 'x'.pdf": "named",
    "src/pages/a/one.md": "[x](<my file (1) & 'x'.pdf>)\n",
    "src/pages/a/two.md": "text\n",
    "src/pages/b.html": '{{ layout main }}<a href="{{ asset /pages/a/t.csv }}">t</a>',
    "src/pages/a/t.csv": "1,2",
    "src/pages/other.md": "---\nlayout: other\n---\ntext\n",
  });
  const online = () =>
    files(join(dir, "dist/assets/images")).map((name) => name.replace(/\.\w{8}\./, "."));
  const all = ["logo.svg", "my file (1) & 'x'.pdf", "t.csv"];
  const first = build(dir);
  assert.equal(first.status, 0, first.out);
  assert.match(first.out, /^2 files next to pages stay offline.*: in.svg, private.pdf$/m);
  assert.deepEqual(online(), all);
  assert.match(page("en/other.html"), /<svg>inline<\/svg>/);
  assert.doesNotMatch(build(dir).out, /offline|problem/);

  // A page that changes decides for itself alone
  edit({ "src/pages/a/two.md": "[p](../private.pdf)\n" });
  assert.match(build(dir).out, /^2 pages made/m);
  assert.deepEqual(online(), [...all, "private.pdf"].sort());
  edit({ "src/pages/a/one.md": "no link\n" });
  assert.match(build(dir).out, /my file/);
  assert.deepEqual(online(), ["logo.svg", "private.pdf", "t.csv"]);
  edit({ "src/pages/a/two.md": "---\nlayout: other\n---\n" });
  build(dir);
  assert.deepEqual(online(), ["logo.svg", "t.csv"], "the others still have the layout's");

  // What is lost comes back, and what should not be there goes
  rmSync(join(dir, "dist/assets/images"), { recursive: true });
  build(dir);
  assert.deepEqual(online(), ["logo.svg", "t.csv"]);
  rmSync(join(dir, ".plumelet/linked"));
  build(dir);
  assert.deepEqual(online(), ["logo.svg", "t.csv"]);
  edit({ "src/pages/logo.svg": "<svg>new</svg>" });
  build(dir);
  assert.deepEqual(online(), ["logo.svg", "t.csv"]);
});

test("what is left of Eta gets what to write instead", () => {
  const readme = readFileSync(new URL("../README.md", import.meta.url), "utf8");
  const pairs = [
    ...[...readme.matchAll(/^\| (`<%[^|]*`) \| (`.*`) \|$/gm)].flatMap(([, eta, now]) => {
      const tags = [...eta.matchAll(/<%.*?%>/g)].map(String);
      const nows = [...now.matchAll(/{{.*?}}/g)].map(String);
      return tags.map((tag, i) => [tag, nows[i].replace("who='<b>Ann</b>'", "name='…'")]);
    }),
    ...[...readme.matchAll(/^ {2}line \d+: (<%.*%>) {2}-> {2}(.*)$/gm)].map((m) => m.slice(1)),
    ["<%= getRouteUrl('about') %>", "{{ url about }}"],
    ["<%= absoluteUrl(getLocalizedUrl(currentPage, l), siteUrl) %>", "{{ full here l }}"],
    ["<%= getLocalizedUrl(currentPage, defaultLocale) %>", "{{ here default }}"],
    ["<%~ inline_asset('/assets/styles/main.css') %>", "{{ raw inline /assets/styles/main.css }}"],
    ["<%= rtl ? 'rtl' : 'ltr' %>", "{{ direction }}"],
    ["<%= t('a.b') || 'Site' %>", "{{ t a.b }}"],
    ["<%= post.frontmatter.date ?? '' %>", "{{ post.date }}"],
    ["<% for (const l of alternates) { %>", "{{ each l in languages }}"],
    ["<% if (post.frontmatter.draft) { %>", "{{ if post.draft }}"],
    ["<% if (a !== b) { %>", "{{ if a != b }}"],
    ["<% for (const item of navItems) { %>", "{{ each item in menu }}"],
    ["<% if (!isCurrentLocale(l)) { %>", "{{ if l != locale }}"],
    ["<%= t('names.' + l) %>", "{{ t names.[l] }}"],
    [
      "<%~ body.replace('<!-- a -->', () => include('/partials/a')) %>",
      "{{ body with a at '<!-- a -->' }}",
    ],
    ["<%= themeColor || '#fff' %>", "?"],
    ["<% if (a && b) { %>", "?"],
    ["<% for (const post of pagesIn('blog').filter(Boolean)) { %>", "?"],
    ["<%= `a${b}` %>", "?"],
    ["<%~ JSON.stringify(locales) %>", "?"],
    ["<% %>", "?"],
    ["<%= %>", "?"],
  ];
  assert.ok(pairs.length > 28);
  for (let at = 0; at < pairs.length; at += 20) {
    const part = pairs.slice(at, at + 20);
    const { dir } = site({ "src/pages/z.html": part.map(([eta]) => eta).join("\n") });
    const { status, out } = build(dir);
    assert.equal(status, 1);
    const lines = out.split("\n").filter((line) => line.startsWith("  line"));
    assert.deepEqual(
      lines,
      part.map(([eta, now], i) => `  line ${i + 1}: ${eta}  ->  ${now}`),
    );
  }
  const { dir, edit } = site({ "src/pages/old.eta": "x", "src/pages/a.md": "a\n" });
  assert.match(build(dir).out, /^src\/pages\/old.eta is not made: rename/m);
  rmSync(join(dir, "src/layouts/main.html"), { force: true });
  edit({ "src/layouts/main.eta": "x" });
  assert.match(build(dir).out, /there is no src\/layouts\/main.html, but there is .*main.eta/);
  for (const broken of [
    "<%",
    "<%=",
    "<% t(",
    "<%~ t('é".padEnd(99, "é"),
    "<% for (const",
    "<%= t('",
    "<% if (",
  ]) {
    edit({ "src/layouts/main.html": broken });
    const { status, out } = build(dir);
    assert.equal(status, 1, out);
    assert.match(out, /main.html is for Eta/);
    assert.ok(!out.includes("\ufffd"));
  }
});

test("the README's way from Eta", () => {
  const readme = readFileSync(new URL("../README.md", import.meta.url), "utf8");
  const section = readme.split("### Coming from Eta\n")[1].split("\n## ")[0];
  const [script, include] = [...section.matchAll(/^  ```\w+\n([^]*?)^  ```$/gm)].map((m) => m[1]);
  const table = [...section.matchAll(/^\| `<%.* \| (.*) \|$/gm)].map(([, cell]) => cell).join("\n");
  assert.ok(script && include && table.split("\n").length === 8);
  const color = "`{{ page.color }}`, and `{{ post.color }}`";
  assert.ok(table.includes(color));
  const { dir, page, edit } = site({
    "src/data/en.json": '{ "home": { "title": "Home" }, "about": { "text": "By {{who}}" } }',
    "src/data/fr.json": '{ "home": { "title": "Accueil" }, "about": { "text": "De {{who}}" } }',
    "src/layouts/main.html": "{{ raw body }}[{{ page.color }}]",
    "src/partials/head.html": "HEAD",
    "src/pages/blog/a.md": "---\ncolor: red\n---\nx\n",
    "src/pages/b.html": `${table.replace(color, "").replace(" and `{{ raw body }}`", "")}${include}`,
    "team.json": '["Ann", "Bo & Co"]',
    "team.mjs": script.replace(/^ {2}/gm, ""),
  });
  assert.equal(spawnSync("node", ["team.mjs"], { cwd: dir }).status, 0);
  const { status, out } = build(dir);
  assert.equal(status, 0, out);
  assert.match(page("fr/b.html"), /HEAD[^]*Accueil[^]*De <b>Ann<\/b>[^]*<li>Bo &amp; Co<\/li>/);
  assert.match(page("en/blog/a.html"), /\[red\]/);
  for (const [template, message] of [
    ["<p><%= title %></p>", /z.html is for Eta[^]*line 1: <%= title %> {2}-> {2}{{ title }}\n/],
    ["{{ title.toUpperCase() }}", /there is no "title.toUpperCase/],
    ["{{ each l in languages }}{{ l.name }}{{ end }}", /l is a text, and has no "name"/],
  ]) {
    edit({ "src/pages/z.html": template });
    assert.match(build(dir).out, message);
  }
});

test("install.sh puts the program in a folder, and refuses another one", () => {
  const dir = mkdtempSync(join(tmpdir(), "plumelet-install-"));
  const name = `${process.platform === "darwin" ? "macos" : "linux"}-${process.arch}`;
  const file = `plumelet-${name}.tar.gz`;
  mkdirSync(join(dir, "release"));
  copyFileSync(program, join(dir, "plumelet"));
  chmodSync(join(dir, "plumelet"), 0o755);
  spawnSync("tar", ["czf", join("release", file), "plumelet"], { cwd: dir });
  const sum = createHash("sha256")
    .update(readFileSync(join(dir, "release", file)))
    .digest("hex");
  const install = (sums) => {
    writeFileSync(join(dir, "release/SHA256SUMS"), sums);
    const { status, stdout, stderr } = spawnSync(
      "sh",
      [fileURLToPath(new URL("../install.sh", import.meta.url))],
      {
        encoding: "utf8",
        env: {
          ...process.env,
          HOME: dir,
          SHELL: "/bin/zsh",
          PLUMELET_FROM: `file://${dir}/release`,
        },
      },
    );
    return { status, out: stdout + stderr };
  };
  const other = install(`${"0".repeat(64)}  ${file}\n`);
  assert.equal(other.status, 1);
  assert.match(other.out, /not what was released/);
  assert.ok(!existsSync(join(dir, ".local")));
  assert.equal(install("").status, 1);
  for (let i = 0; i < 2; i++) {
    const { status, out } = install(`${sum}  ${file}\n`);
    assert.equal(status, 0, out);
    assert.match(out, /^Plumelet [\d.]+ is in .*[^]*~\/\.zshrc/);
  }
  const installed = spawnSync(join(dir, ".local/bin/plumelet"), ["--version"], {
    encoding: "utf8",
  });
  assert.match(installed.stdout, /^\d+\.\d+\.\d+\n$/);
  assert.deepEqual(readdirSync(join(dir, ".local/bin")), ["plumelet"]);
  rmSync(dir, { recursive: true });
});

test("the formula for Homebrew is as its script writes it", () => {
  const formula = readFileSync(join(root, "Formula/plumelet.rb"), "utf8");
  const dir = mkdtempSync(join(tmpdir(), "plumelet-formula-"));
  const files = [...formula.matchAll(/(plumelet-[\w-]+\.tar\.gz)"\n *sha256 "(\w{64})"/g)];
  assert.equal(files.length, 3);
  writeFileSync(join(dir, "sums"), files.map(([, name, sum]) => `${sum}  ${name}\n`).join(""));
  const version = /\/download\/v(.*?)\//.exec(formula)[1];
  const { stdout } = spawnSync("sh", ["Formula/formula.sh", version, join(dir, "sums")], {
    cwd: root,
    encoding: "utf8",
  });
  assert.equal(stdout, formula);
  rmSync(dir, { recursive: true });
});

test("the help has all settings, and fits in a terminal", () => {
  const ask = (...words) => spawnSync(program, words, { encoding: "utf8" });
  const settings = ask("help", "settings").stdout;
  const readme = readFileSync(join(root, "README.md"), "utf8");
  const sources = readdirSync(join(root, "src"))
    .filter((name) => /\.[ch]$/.test(name))
    .map((name) => readFileSync(join(root, "src", name), "utf8"))
    .join("");
  const names = [...sources.matchAll(/(?:is_on\(site, |get\(site, S\(|[^_]wanted\()"(\w+)"/g)];
  assert.ok(names.length > 12);
  for (const [, name] of names) {
    assert.ok(settings.includes(`"${name}"`), `${name} is not in the help`);
    assert.ok(readme.includes(name), `${name} is not in the README`);
  }
  const topics = ["", "site", "templates", "settings", "markdown"];
  for (const topic of topics) {
    const { status, stdout } = topic ? ask("help", topic) : ask("--help");
    assert.equal(status, 0);
    for (const line of stdout.split("\n")) assert.ok(line.length <= 80, line);
  }
  assert.equal(ask("help", "x").status, 2);
  assert.match(ask("--al").stderr, /there is no --al/);
});

test("names and lists inside others, in the first lines of a page", () => {
  const { dir, page } = site({
    "src/layouts/main.html":
      "{{ if page.hero }}[{{ page.hero.title }}|{{ page.hero.link.url }}]{{ end }}{{ page.links.1.text }}{{ each p in pages blog }}<i>{{ p.author.name }}</i>{{ end }}{{ raw body }}",
    "src/pages/about.md":
      "---\nhero:\n  title: A & b\n  link: { url: /x }\nlinks:\n  - text: one\n  - text: two\n---\ntext\n",
    "src/pages/blog/a.md": "---\ntitle: A\nauthor:\n  name: Ann\n---\n",
  });
  assert.equal(build(dir).status, 0);
  assert.match(page("en/about.html"), /^\[A &amp; b\|\/x\]two<i>Ann<\/i>/);
  assert.match(page("en/blog/a.html"), /^<i>Ann<\/i>/);
});

test("the folder of a page that is gone goes too, when it is empty", () => {
  const { dir } = site({
    "site.json": '{ "folders": true }',
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/about.md": "a",
    "src/pages/guide/one.md": "one",
    "src/pages/guide/deep/two.md": "two",
  });
  assert.equal(build(dir).status, 0);
  rmSync(join(dir, "src/pages/guide/deep/two.md"));
  assert.match(build(dir).out, /removed dist\/en\/guide\/deep\/two\/index.html/);
  assert.ok(!existsSync(join(dir, "dist/en/guide/deep")));
  assert.ok(existsSync(join(dir, "dist/en/guide/one/index.html")));
  rmSync(join(dir, "src/pages/guide/one.md"));
  build(dir);
  assert.ok(!existsSync(join(dir, "dist/en/guide")));
  assert.ok(existsSync(join(dir, "dist/en/about/index.html")));
});

test("menus with tests at random places are as without a plan", () => {
  // The build of `build.sh check` makes each page both ways, and compares them
  let seed = Number(process.env.SEED ?? Date.now() % 1e9);
  const first = seed;
  const random = (n) => (seed = (seed * 48271) % 2147483647) % n;
  const one = (list) => list[random(list.length)];
  const text = () =>
    one(["", " ", "  ", "a", " b", "c ", " d ", "\n", "<i>e</i>", "<b> f</b> ", "ee"]);
  const test = (depth) => {
    const value = one(["page.path", "nav.section", "nav.title", "page.key", "page.kind"]);
    const other = one(["item.path", "item.section", "item.title", "item.key", "'x'"]);
    const inside = depth ? text() + (random(3) ? "" : test(depth - 1)) + text() : text();
    const otherwise = random(3)
      ? ""
      : `{{ else }}${text()}${random(4) || !depth ? "" : test(depth - 1)}`;
    return `{{ if ${one([`${value} ${one(["==", "!="])} ${other}`, `${other} == ${value}`])} }}${inside}${otherwise}{{ end }}`;
  };
  const menu = () =>
    `{{ each item in menu }}${Array.from({ length: 1 + random(3) }, () => text() + test(2)).join("")}${text()}{{ end }}`;
  const keys = Array.from({ length: 40 }, (_, i) => `p${i}`);
  const layouts = keys.map((key) => [
    `src/layouts/${key}.html`,
    `<p>${text()}${menu()}${text()}${menu()}</p>{{ raw body }}`,
  ]);
  const { dir } = site({
    "routes.config.json": JSON.stringify({
      basePath: { en: "/en" },
      routes: [0, 1, 2, 3].map((k) => ({
        section: `S${k % 3}`,
        pages: keys.slice(k * 10, k * 10 + 10).map((key) => ({ key, title: one(["x", "T", key]) })),
      })),
    }),
    ...Object.fromEntries(layouts),
    ...Object.fromEntries(
      keys.flatMap((key) =>
        ["", "-b"].map((more) => [
          `src/pages/${key}${more}.md`,
          `---\nlayout: ${key}\nkind: ${one(["x", "S1", key])}\n---\ntext\n`,
        ]),
      ),
    ),
  });
  const { status, out } = build(dir);
  assert.equal(status, 0, `SEED=${first} ${out}`);
});

test("a menu from folders", () => {
  const head = (lines) => `---\n${lines}\n---\ntext\n`;
  const menu =
    "{{ each m in menu }}{{ m.section }}/{{ m.starts }}/{{ m.title }}={{ m.path }} {{ end }}";
  const routes = (list) => JSON.stringify({ basePath: { en: "/en", fr: "/fr" }, routes: list });
  const { dir, page, edit } = site({
    "routes.config.json": routes([{ folder: "." }]),
    "src/layouts/main.html": `${menu}|{{ nav.next.title }}|{{ raw body }}`,
    "src/pages/index.md": head("title: Home"),
    "src/pages/about.fr.md": head("title: À propos"),
    "src/pages/guide.md": head("title: The guide"),
    "src/pages/guide/b.md": head("title: B\norder: 1.5"),
    "src/pages/guide/a.md": "# A\n",
    "src/pages/guide/last-steps/index.md": head("title: Steps\norder: 9"),
    "src/pages/guide/last-steps/deep/x.md": head("title: X"),
    "src/pages/guide/draft.md": head("title: Secret\ndraft: true"),
    "src/pages/only-fr/c.fr.md": head("title: C"),
    "src/pages/only-fr/some_page.html": "{{ layout main }}",
  });
  const shown = (path) => page(path).split("|")[0].trim();
  const guide = (l) =>
    `The guide//The guide=/${l}/guide The guide//B=/${l}/guide/b The guide//A=/${l}/guide/a The guide/Steps/Steps=/${l}/guide/last-steps The guide//X=/${l}/guide/last-steps/deep/x`;
  assert.equal(build(dir).status, 0);
  assert.equal(
    shown("en/index.html"),
    `//Home=/en/ //About=/en/about ${guide("en")} Only fr//Some page=/en/only-fr/some_page`,
  );
  assert.equal(
    shown("fr/index.html"),
    `//Home=/fr/ //À propos=/fr/about ${guide("fr")} Only fr//C=/fr/only-fr/c Only fr//Some page=/fr/only-fr/some_page`,
  );
  assert.match(page("en/guide/b.html"), /\|A\|/);
  tick();
  build(dir);
  assert.match(build(dir).out, /^0 pages made/m);

  edit({ "src/pages/guide/a.md": "# A\n\nmore\n" });
  assert.match(build(dir).out, /^2 pages made/m);
  edit({ "src/pages/guide/a.md": "---\norder: 1\n---\n# First\n" });
  assert.match(build(dir).out, / 0 unchanged/);
  assert.match(shown("en/index.html"), /First=\S+ The guide\/\/B=/);
  edit({ "src/pages/guide/new.md": "# New\n" });
  build(dir);
  assert.match(shown("fr/about.html"), /New=\/fr\/guide\/new/);

  // With what is written by hand, which comes first, and once
  edit({
    "routes.config.json": routes([
      { key: "guide/b", path: "/bee", title: "Bee" },
      {
        section: { en: "Guide", fr: "Le guide" },
        folder: "guide",
        pages: [{ key: "guide/new", title: "Newest" }],
      },
      { key: "guide/a", hidden: true },
      { section: "Rest", pages: [{ folder: "./only-fr/" }] },
    ]),
  });
  assert.equal(build(dir).status, 0);
  assert.equal(
    shown("en/index.html"),
    "//Bee=/en/bee Guide//Newest=/en/guide/new Guide//The guide=/en/guide Guide/Steps/Steps=/en/guide/last-steps Guide//X=/en/guide/last-steps/deep/x Rest/Only fr/Some page=/en/only-fr/some_page",
  );
  assert.match(shown("fr/index.html"), /Le guide\/\/Newest=/);

  edit({ "routes.config.json": routes([{ folder: "gone" }]) });
  assert.match(build(dir).out, /there is no folder src\/pages\/gone/);
  edit({
    "routes.config.json": routes([{ folder: "guide" }]),
    "src/pages/guide/b.md": head("order: first"),
  });
  assert.match(build(dir).out, /guide\/b.md: the order in a menu is a number, not "first"/);
});

test("each tag has a page, and a page links to its tags", () => {
  const post = (title, date, tags, more = "") =>
    `---\ntitle: ${title}\ndate: ${date}\ntags: ${tags}\n${more}---\ntext\n`;
  const { dir, page, edit } = site({
    "src/layouts/main.html": "<title>{{ title }}</title>{{ raw tags }}|{{ raw body }}",
    "src/pages/tags/[tag].html":
      "{{ layout main }}<h1>{{ tag }}</h1>{{ each p in tagged tag }}{{ p.title }}:{{ each t in p.tags }}{{ t.title }},{{ end }} {{ end }}",
    "src/pages/tags.html":
      '{{ each t in tags }}<a href="{{ t.path }}">{{ t.title }}</a>{{ t.count }} {{ end }}',
    "src/pages/blog/a.md": post("Old", "2026-01-01", "[C++, Été chaud, C++]"),
    "src/pages/blog/b.md": post("New", "2027-01-01", "C++, C#"),
    "src/pages/blog/b.fr.md": post("Neuf", "2027-01-01", "[fr only]"),
    "src/pages/blog/c.md": post("Secret", "2027-01-02", "[C++, hidden]", "draft: true\n"),
  });
  assert.equal(build(dir).status, 0);
  assert.equal(
    page("en/blog/a.html"),
    '<title>Old</title><a href="/en/tags/cplusplus" rel="tag">C++</a> <a href="/en/tags/été-chaud" rel="tag">Été chaud</a>|<p>text</p>',
  );
  assert.equal(
    page("en/tags/cplusplus.html"),
    "<title>C++</title>|<h1>C++</h1>New:C++,C#, Old:C++,Été chaud,",
  );
  assert.equal(
    page("en/tags.html"),
    '<a href="/en/tags/csharp">C#</a>1 <a href="/en/tags/cplusplus">C++</a>2 <a href="/en/tags/été-chaud">Été chaud</a>1'
      .split(/(?<=\d) /)
      .sort((a, b) => (a.match(/tags.([^"]*)/)[1] < b.match(/tags.([^"]*)/)[1] ? -1 : 1))
      .join(" "),
  );
  assert.deepEqual(readdirSync(join(dir, "dist/fr/tags")).sort(), [
    "cplusplus.html",
    "fr-only.html",
    "été-chaud.html",
  ]);
  assert.match(page("sitemap-fr.xml"), /fr\/tags\/fr-only/);
  assert.ok(!files(join(dir, "dist")).some((path) => /hidden|\[tag\]/.test(path)));
  assert.match(build(dir).out, /^0 pages made/m);

  // One edit: the tag goes, and its page; another gets a new spelling
  edit({ "src/pages/blog/b.md": post("New", "2027-01-01", "[c++]") });
  assert.match(
    build(dir).out,
    /the tags "C\+\+" in blog\/a.md and "c\+\+" in blog\/b.md have the same address, and so one page\n(?! .*the tags)/,
  );
  assert.ok(!existsSync(join(dir, "dist/en/tags/csharp.html")));
  // A page written by hand comes before the template
  edit({ "src/pages/tags/cplusplus.md": "by hand" });
  build(dir);
  assert.match(page("en/tags/cplusplus.html"), /by hand/);
});

test("mistakes with tags are told", () => {
  const out = (files) => build(site(files).dir).out;
  assert.match(
    out({ "src/layouts/main.html": "{{ raw tags }}" }),
    /main.html: there is no src\/pages\/tags\/\[tag\].html/,
  );
  assert.match(out({ "src/pages/tags/[tag].md": "x" }), /has to be .html/);
  assert.match(
    out({ "src/pages/a/[tag].html": "", "src/pages/b/[tag].html": "" }),
    /two templates/,
  );
  const template = { "src/pages/tags/[tag].html": "{{ tag }}" };
  assert.match(
    out({ ...template, "src/pages/a.html": "{{ tag }}" }),
    /a.html: {{ tag }} is only in/,
  );
  assert.match(
    out({ ...template, "src/pages/a.md": "---\ntags: [ok, '?!']\n---\n" }),
    /the tag "\?!" has nothing for an address: in a.md/,
  );
});

test("a folder has a feed, in each language", () => {
  const { dir, page, edit } = site({
    "site.json": '{ "siteUrl": "https://x.y", "feeds": ["my blog"] }',
    "src/layouts/main.html": "{{ full feed 'my blog' }}{{ raw body }}".replaceAll("'", ""),
    "src/data/en.json": '{ "site": { "name": "A & B", "description": "All of <it>" } }',
    "src/pages/my blog/é.md":
      '---\ntitle: "1 < 2 & \u0001"\ndate: 2027-01-31T08:30:00+01:00\ndescription: Why\ntags: [a&b]\n---\n',
    "src/pages/my blog/b.md": "---\ntitle: No date\ndate: soon\n---\n",
    "src/pages/my blog/c.md": "---\ntitle: Old\ndate: 2026-02-03\n---\n",
    "src/pages/my blog/d.md": "---\ntitle: Secret\ndraft: true\n---\n",
  });
  assert.equal(build(dir).status, 0);
  assert.match(page("en/about.html"), /^https:\/\/x.y\/en\/my%20blog\/feed.xml/);
  const feed = xml(page("en/my blog/feed.xml"));
  assert.deepEqual(feed, {
    title: "A & B",
    link: "https://x.y/en",
    description: "All of <it>",
    language: "en",
    "atom:link": "https://x.y/en/my%20blog/feed.xml",
    item: [
      {
        title: "No date",
        link: "https://x.y/en/my%20blog/b",
        guid: "https://x.y/en/my%20blog/b",
      },
      {
        title: "1 < 2 &  ",
        link: "https://x.y/en/my%20blog/%C3%A9",
        guid: "https://x.y/en/my%20blog/%C3%A9",
        pubDate: "Sun, 31 Jan 2027 07:30:00 GMT",
        description: "Why",
        category: "a&b",
      },
      {
        title: "Old",
        link: "https://x.y/en/my%20blog/c",
        guid: "https://x.y/en/my%20blog/c",
        pubDate: "Tue, 03 Feb 2026 00:00:00 GMT",
      },
    ],
  });
  assert.equal(xml(page("fr/my blog/feed.xml")).language, "fr");
  const before = page("en/my blog/feed.xml");
  assert.match(build(dir).out, /^0 pages made/m);
  edit({ "src/pages/my blog/c.md": "---\ntitle: Newer\ndate: 2026-02-03\n---\n" });
  assert.match(build(dir).out, /^2 pages made/m);
  assert.equal(page("en/my blog/feed.xml"), before.replace("Old", "Newer"));
  edit({ "site.json": '{ "siteUrl": "https://x.y" }' });
  assert.match(build(dir).out, /site.json has no feed for "my blog"/);
  edit({ "src/layouts/main.html": "{{ raw body }}" });
  build(dir);
  assert.ok(!existsSync(join(dir, "dist/en/my blog/feed.xml")));
  edit({ "site.json": '{ "feeds": ["my blog"] }' });
  assert.match(build(dir).out, /feeds need a `siteUrl`/);
});

test("of two ways to write the same link, always the same one is told", () => {
  const links = Array.from(
    { length: 9 },
    (_, i) => `[a](${i % 2 ? "#x" : "/b.md#x"}) [b](${i % 2 ? "/c.md" : "c.md"})`,
  );
  const { dir, edit } = site({ "src/pages/b.md": links.join(" ") });
  const told = () => build(dir).out.match(/^ {3}.*$/gm);
  const first = told();
  assert.ok(first.some((line) => line.includes('/en/b has no #x (written "#x")')));
  edit({ "src/pages/about.md": "other" });
  assert.deepEqual(told(), first);
  edit({ "src/pages/b.md": links.reverse().join(" ") });
  assert.deepEqual(told(), first);
});

test("links to a heading that is not there are told, also when only the other page changed", () => {
  const { dir } = site({
    "src/layouts/main.html":
      '<a href="#content">x</a><main id="content">{{ raw body }}</main><a href="/b#in-layout">y</a>',
    "src/pages/a.md":
      "[1](b.md#two-words) [2](b.md#gone) [3](#here) [4](#top) [5](#nowhere) [6](b.md#h%C3%A9) [7](b.md#/route) [8](b.md#own)\n\n# Here\n",
    "src/pages/b.md": '# Two words\n\n## Hé\n\n<p id="in-layout">x</p>\n\n<a name="own"></a>\n',
    "src/pages/c.md": "[1](b.md?x=1#gone) [1](b.md?x=1#gone)\n",
  });
  const told = () =>
    build(dir)
      .out.split("\n")
      .filter((line) => / has no #/.test(line))
      .map((line) => line.trim())
      .sort();
  const both = (line) => [line, line.replace("/en/", "/fr/")];
  const gone = both('/en/b has no #gone (written "b.html#gone"): linked from a.md and 1 more');
  const nowhere = both('/en/a has no #nowhere (written "#nowhere"): linked from a.md');
  assert.deepEqual(told(), [...nowhere, ...gone].sort());
  assert.deepEqual(told(), [...nowhere, ...gone].sort(), "again");
  const write = (name, text) => writeFileSync(join(dir, "src/pages", name), text);
  // Only the page that they lead to changes
  write(
    "b.md",
    '# Three words\n\n## Gone\n\n## Hé\n\n<p id="in-layout">x</p>\n\n<a name=own></a>\n',
  );
  const two = both('/en/b has no #two-words (written "b.html#two-words"): linked from a.md');
  assert.deepEqual(told(), [...nowhere, ...two].sort());
  write("a.md", "a");
  assert.deepEqual(told(), []);
  write("b.md", '<p id="in-layout">x</p>');
  assert.deepEqual(
    told(),
    both('/en/b has no #gone (written "b.html?x=1#gone"): linked from c.md'),
    "of a page that was not made again",
  );
  rmSync(join(dir, "src/pages/c.md"));
  assert.deepEqual(told(), []);
});

test("a page that no menu has is told when `allInMenu` says so", () => {
  const { dir } = site({
    "site.json": '{ "allInMenu": true, "checks": "error" }',
    "routes.config.json": JSON.stringify({
      basePath: { en: "" },
      routes: [
        {
          section: "A",
          pages: [
            { key: "a", title: "A" },
            { key: "about", title: "B" },
          ],
        },
        { key: "off", hidden: true },
      ],
    }),
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/index.md": "a",
    "src/pages/a.md": "a",
    "src/pages/off.md": "a",
    "src/pages/sub/lost.md": "a",
  });
  for (let i = 0; i < 2; i++) {
    const { status, out } = build(dir);
    assert.equal(status, 1);
    assert.match(out, /1 problem found:\n {3}src\/pages\/sub\/lost.md is in no menu/);
  }
  writeFileSync(join(dir, "site.json"), '{ "checks": "error" }');
  assert.equal(build(dir).status, 0);
});

// As CI has it: a new checkout, and of the last run only this folder
test(
  "a build that only has the cache of images is as one from nothing, and makes none again",
  { skip: program.endsWith("-dev") },
  async () => {
    const { dir } = site({
      "site.json": '{ "imageWidth": 600 }',
      "src/layouts/main.html": "{{ raw body }}",
      "src/pages/about.md": "![a](/assets/images/a.webp) ![b](/assets/images/b.png) ![c](c.jpg)\n",
      "src/assets/images/a.jpg": await picture(900, "jpeg"),
      "src/assets/images/b.png": await picture(300, "png"),
      "src/pages/c.jpg": await picture(700, "jpeg"),
    });
    assert.match(build(dir).out, /images? made smaller/);
    const cache = join(dir, ".plumelet/cache");
    const checkout = (change) => {
      const other = mkdtempSync(join(tmpdir(), "plumelet-ci-"));
      for (const name of ["src", "site.json", "routes.config.json"])
        cpSync(join(dir, name), join(other, name), { recursive: true });
      cpSync(cache, join(other, ".plumelet/cache"), { recursive: true });
      change?.(join(other, ".plumelet/cache"));
      const { status, out } = build(other);
      assert.equal(status, 0);
      assert.deepEqual(files(join(other, "dist")), files(join(dir, "dist")));
      for (const name of files(join(dir, "dist")))
        assert.ok(
          readFileSync(join(other, "dist", name)).equals(readFileSync(join(dir, "dist", name))),
          name,
        );
      rmSync(other, { recursive: true });
      return out;
    };
    assert.doesNotMatch(checkout(), /made smaller/);
    // Of another version: those have other names
    assert.match(
      checkout((folder) => {
        for (const name of readdirSync(folder))
          renameSync(join(folder, name), join(folder, `${name}x`));
      }),
      /made smaller/,
    );
    // Some are missing
    for (const name of readdirSync(cache)) {
      assert.match(
        checkout((folder) => rmSync(join(folder, name))),
        /1 image made smaller/,
        name,
      );
    }
  },
);

test(
  "of an image next to a page only the WebP is made, and of the same one in the assets both",
  { skip: program.endsWith("-dev") },
  async () => {
    const image = await sharp(await photo(700, 60))
      .png()
      .toBuffer();
    const beside = { "src/layouts/main.html": "{{ raw body }}", "src/pages/a/sea.png": image };
    const text = "![Sea](a/sea.png)\n";
    const both = { "src/assets/images/sea.png": image };
    const shown = `${text}![Sea](/assets/images/sea.png)\n`;
    const { dir, edit } = site({ ...beside, "src/pages/about.md": text });
    const made = (folder) =>
      files(join(folder, "dist/assets/images")).map((name) => [
        name.replace(/\.\w{8}\./, "."),
        readFileSync(join(folder, "dist/assets/images", name)).length,
      ]);
    assert.match(build(dir).out, /1 image made smaller/);
    assert.deepEqual(
      made(dir).map(([name]) => name),
      ["sea.webp"],
    );
    assert.equal(
      readdirSync(join(dir, ".plumelet/cache")).some((name) => !name.endsWith(".webp")),
      false,
    );
    // Then the other way is wanted as well
    edit({ ...both, "src/pages/about.md": shown });
    assert.match(build(dir).out, /1 image made smaller/);
    const size = Object.fromEntries(made(dir))["sea.png"];
    assert.ok(size < image.length, `${size} of ${image.length}`);
    assert.doesNotMatch(build(dir).out, /made smaller/);
    // Both at once, which two threads may do at the same time
    for (let i = 0; i < 5; i++) {
      const at_once = site({ ...beside, ...both, "src/pages/about.md": shown });
      assert.equal(build(at_once.dir).status, 0);
      assert.deepEqual(made(at_once.dir), made(dir));
    }
    // With another name in the assets, a page shows that one, and not `sea.png`
    const other = site({
      ...beside,
      "src/pages/about.md": shown.replace("images/sea", "images/lake"),
      "src/assets/images/lake.png": image,
    });
    assert.equal(build(other.dir).status, 0);
    assert.deepEqual(
      made(other.dir).map(([name]) => name),
      ["lake.png", "lake.webp", "sea.webp"],
    );
    // A WebP made by hand takes the place in the assets, and next to pages
    const own = site({
      ...beside,
      "src/pages/about.md": text,
      "src/assets/images/sea.webp": await picture(10, "webp"),
    });
    assert.equal(build(own.dir).status, 0);
    assert.ok(made(own.dir).some(([name, n]) => name === "sea.png" && n === size));
  },
);

test("line ends of Windows", () => {
  const text =
    "---\ntitle: Hi\ndate: 2025-01-01\n---\n\n# One\n\ntwo\nlines\n\n```js\na\n\nb\n```\n";
  const { dir, page } = site({
    "src/pages/posts/a.md": text,
    "src/pages/posts/b.md": text.replaceAll("\n", "\r\n"),
    "src/pages/list.html": "{{ each p in pages posts }}[{{ p.title }} {{ p.date }}]{{ end }}",
  });
  build(dir);
  assert.match(page("en/posts/b.html"), /^<title>Hi<\/title><h1/);
  assert.equal(page("en/posts/b.html"), page("en/posts/a.html"));
  assert.equal(page("en/list.html"), "[Hi 2025-01-01][Hi 2025-01-01]");
});

test("a page can be a template in one language, and Markdown in another", () => {
  const { dir, page } = site({
    "src/pages/a.html": "{{ layout main }}<p>template</p>",
    "src/pages/a.fr.md": "# Texte\n",
    "src/pages/b.md": "# Text\n",
    "src/pages/b.fr.html": "{{ layout main }}<p>modèle</p>",
  });
  assert.equal(build(dir).status, 0);
  assert.match(page("en/a.html"), /<p>template/);
  assert.match(page("fr/a.html"), /<h1 id="texte">/);
  assert.match(page("en/b.html"), /<h1 id="text">/);
  assert.match(page("fr/b.html"), /<\/title><p>modèle/);
  const both = site({ "src/pages/about.html": "x" });
  assert.match(build(both.dir).out, /about.md: there is a .md and a .html for this page/);
});

test("what a build made that did not end goes with its page too", () => {
  const { dir, page, edit } = site({ "src/pages/b.md": "# B\n" });
  build(dir);
  edit({ "src/pages/c.md": "# C\n", "src/pages/z.html": "{{ nothing }}" });
  assert.equal(build(dir).status, 1);
  assert.match(page("en/b.html"), /B/);
  for (const name of ["b.md", "c.md", "z.html"]) rmSync(join(dir, "src/pages", name));
  assert.equal(build(dir).status, 0);
  for (const name of ["b", "c"]) assert.ok(!existsSync(join(dir, `dist/en/${name}.html`)), name);
  assert.deepEqual(readdirSync(join(dir, ".plumelet")).sort(), [
    "assets",
    "drafts",
    "extras",
    "images",
    "pages",
  ]);
});

test("templates share a layout, but not what depends on their title", () => {
  const { dir, page, edit } = site({
    "src/pages/x.html": "{{ layout main }}{{ title = t hello name='x' }}<p>x</p>",
    "src/pages/y.html": "{{ layout main }}{{ title = page.key }}<p>y</p>",
    "src/layouts/main.html": "<title>{{ title }}</title>{{ raw body }}<i>{{ page.key }}</i>",
  });
  build(dir);
  assert.equal(page("en/x.html"), "<title>Hello x</title><p>x</p><i>x</i>");
  assert.equal(page("fr/y.html"), "<title>y</title><p>y</p><i>y</i>");
  edit({
    "src/pages/y.html": "{{ layout main }}<p>y</p>",
    "src/pages/about.md": "---\nlayout: other\n---\n",
    "src/layouts/other.html": "{{ raw body }}",
    "src/layouts/main.html":
      "{{ if title == 'Hello x' }}{{ t hello name=title }}{{ end }}{{ if title == 'z' }}{{ t nope }}{{ include nope }}{{ end }}{{ body }}",
  });
  assert.doesNotMatch(build(dir).out, /problem/);
  assert.equal(page("en/x.html"), "Hello Hello x<p>x</p>");
  assert.equal(page("en/y.html"), "<p>y</p>");
});

test("many translations, and many folders", () => {
  const texts = { 'q"\\é\n': "a\tb", "a.b": "no" };
  const files = {
    "src/layouts/main.html": "{{ raw body }}{{ t many.k77 }}{{ t many.99 }}{{ t a.b }}",
  };
  for (let i = 0; i < 100; i++) texts[`k${i}`] = `text ${i}`;
  for (let i = 0; i < 600; i++) files[`src/pages/${i % 7}/${i % 50}/p${i}.md`] = `# P${i}\n`;
  const data = JSON.stringify({ many: texts, a: { b: "yes" } });
  // The first of a name counts
  files["src/data/en.json"] = files["src/data/fr.json"] = data.replace(
    '"k0"',
    '"k77":"first","k0"',
  );
  const { dir, page } = site(files);
  assert.equal(made(build(dir)), 1202);
  assert.match(page("en/3/17/p17.html"), /P17<\/h1> firstmany.99yes/);
});

test("sitemaps and the like are made again when they are gone, or others", () => {
  const { dir, page, edit } = site({ "public/site.webmanifest": '{ "display": "browser" }' });
  build(dir);
  const first = ["sitemap-en.xml", "index.html", "en/404.html", "fr/site.webmanifest"].map(page);
  assert.match(first[3], /browser/);
  assert.equal(made(build(dir)), 0);
  rmSync(join(dir, "dist/en/404.html"));
  edit({ "dist/sitemap-en.xml": "other" });
  assert.equal(made(build(dir)), 0);
  assert.equal(page("sitemap-en.xml"), first[0]);
  assert.equal(page("en/404.html"), first[2]);
  edit({ "public/site.webmanifest": '{ "display": "fullscreen" }' });
  build(dir);
  assert.match(page("fr/site.webmanifest"), /fullscreen/);
});

test("many lists of many pages", () => {
  const posts = {};
  for (let i = 0; i < 1500; i++)
    posts[`src/pages/posts/p${i}.md`] = `---\ndate: ${2000 + i}\n---\n# Post ${i}\n`;
  for (let i = 0; i < 20; i++)
    posts[`src/pages/list${i}.html`] =
      "{{ each p in pages posts }}<b>{{ p.title }}</b>{{ if page.key == 'list3' }}!{{ end }}{{ end }}";
  const { dir, page } = site(posts);
  assert.equal(made(build(dir)), 3042);
  const html = page("en/list3.html");
  assert.ok(html.startsWith("<b>Post 1499</b>!<b>Post 1498</b>!"));
  assert.equal(html.match(/<b>/g).length, 1500);
  assert.equal(page("fr/list4.html"), html.replaceAll("!", ""));
});

test("a page that comes or goes changes the links to it", () => {
  const { dir, page, edit } = site({ "src/pages/about.md": "[the shop](shop.html)\n" });
  assert.match(
    build(dir).out,
    /\/en\/shop.html \(written "shop.html"\) does not exist: linked from about.md/,
  );
  edit({ "src/pages/shop.md": "# Shop\n" });
  assert.doesNotMatch(build(dir).out, /problem/);
  assert.match(page("en/about.html"), /href="\/en\/shop"/);
  rmSync(join(dir, "src/pages/shop.md"));
  assert.match(build(dir).out, /removed dist\/en\/shop.html[^]*does not exist/);
  assert.ok(!existsSync(join(dir, "dist/en/shop.html")));
  rmSync(join(dir, "src/pages/about.md"));
  assert.match(build(dir).out, /removed dist\/en\/about.html/, "also after a build with problems");
});

test("a page of one language comes before the shared one", () => {
  const { dir, page } = site({ "src/pages/about.fr.md": "# Français\n" });
  build(dir);
  assert.match(page("fr/a-propos.html"), /Français/);
  assert.match(page("en/about.html"), /About/);
  rmSync(join(dir, "src/pages/about.fr.md"));
  build(dir);
  assert.match(page("fr/a-propos.html"), /About/);
});

test("lists of pages, newest first, follow their pages", () => {
  const { dir, page, edit } = site({
    "src/pages/news.html":
      "{{ layout main }}{{ each post in pages posts }}[{{ post.title }} {{ post.date }} {{ post.path }}]{{ end }}",
    "src/pages/posts/old.md": "---\ndate: 2024-01-01\n---\n# Old\n",
    "src/pages/posts/new.md": '---\ndate: "2025-01-01"\ntitle: Newer # really\n---\n',
  });
  build(dir);
  assert.match(
    page("en/news.html"),
    /\[Newer 2025-01-01 \/en\/posts\/new\]\[Old 2024-01-01 \/en\/posts\/old\]/,
  );
  edit({ "src/pages/posts/old.md": "---\ndate: 2026-01-01\n---\n# Old & new\n" });
  assert.equal(made(build(dir)), 4);
  assert.match(page("en/news.html"), /\[Old &amp; new 2026-01-01 [^\]]*\]\[Newer/);
});

test("with many pages, outputs that are gone are made again", async () => {
  // Then it looks at the folders of dist/ and not at each file, once they are two seconds old
  const files = Object.fromEntries(
    Array.from({ length: 400 }, (_, i) => [
      `src/pages/${["a", "a/b", "a-c"][i % 3]}/p${i}.md`,
      `# P${i}\n\n[next](/en/a/p${(i * 3) % 399})\n`,
    ]),
  );
  const { dir, page, edit } = site(files);
  const at = (path) => join(dir, "dist/en", path);
  const wait = () => new Promise((done) => setTimeout(done, 2100));
  const all = made(build(dir));
  await wait();
  assert.equal(made(build(dir)), 0);
  await wait();
  assert.equal(made(build(dir)), 0);
  const steps = [
    [1, () => rmSync(at("a/p0.html"))],
    [1, () => renameSync(at("a/b/p1.html"), at("a/b/other.html"))],
    [133, () => rmSync(at("a-c"), { recursive: true })],
    [133, () => (renameSync(at("a/b"), at("moved")), mkdirSync(at("a/b")))],
    [266, () => (renameSync(at("a"), at("moved2")), mkdirSync(at("a/b"), { recursive: true }))],
    [1, () => edit({ "src/pages/a/p3.md": "# Edited\n" })],
  ];
  for (const [count, change] of steps) {
    change();
    const now = made(build(dir));
    assert.ok(now === count || now === count + 1, `${now} made, and not ${count}: ${change}`);
    assert.equal(made(build(dir)), 0);
    for (const file of Object.keys(files))
      assert.ok(existsSync(at(file.slice(10, -2) + "html")), file);
  }
  assert.match(page("en/a/p3.html"), /Edited/);
  rmSync(join(dir, "dist"), { recursive: true });
  assert.equal(made(build(dir)), all);
});

test("a dead link in a layout is told once, and where it is", () => {
  // Not under the name of a page, which would be another one in each build
  const pages = Array.from({ length: 40 }, (_, i) => [
    `src/pages/p${i}.md`,
    `# P\n\n[x](/en/gone)\n`,
  ]);
  const { dir } = site({
    ...Object.fromEntries(pages),
    "src/layouts/main.html": '<a href="/gone">x</a>{{ raw body }}',
  });
  for (let i = 0; i < 6; i++) {
    rmSync(join(dir, "dist"), { recursive: true, force: true });
    // The build that checks itself finds it in each page too
    const { out } = build(dir);
    assert.match(out, /en\/gone .*does not exist: linked from p0.md and 40 more|and 41 more/);
    assert.match(out, /fr\/gone .*linked from src\/layouts\/main.html\n|and 41 more/);
  }
});

test("a dead link in a layout is still told when the first page with it gets another one", () => {
  const { dir, edit } = site({
    "src/pages/index.html": "{{ layout main }}x",
    "src/pages/a.md": "---\nlayout: dead\n---\n# A\n",
    "src/pages/b.md": "---\nlayout: dead\n---\n# B\n",
    "src/layouts/dead.html": '<a href="/gone">x</a>{{ raw body }}',
  });
  assert.match(build(dir).out, /gone.* does not exist/);
  for (const name of ["a", "b"]) {
    assert.match(build(dir).out, /gone.* does not exist/);
    edit({ [`src/pages/${name}.md`]: "# Another layout\n" });
    (name === "a" ? assert.match : assert.doesNotMatch)(build(dir).out, /gone.* does not exist/);
  }
});

test("HTML that forgets to end a link", () => {
  const pages = {
    end: '<div><a href="x\n',
    text: '<div><a href="x\n\nMore\n',
    inner: '<div><a href="https://a.b"><a href="y\n',
    title: "<div><h2\u0001x\n",
    open: 'a <a href="/en/end">one [two](text.md) [three](text.md)\n',
  };
  const { dir, page } = site(
    Object.fromEntries(
      Object.entries(pages).map(([name, text]) => [`src/pages/${name}.md`, `# A\n\n${text}`]),
    ),
  );
  build(dir);
  assert.match(page("en/open.html"), /<a href="\/en\/end">one two <a href="\/en\/text">three<\/a>/);
  for (const [name, text] of Object.entries(pages)) {
    assert.ok(page(`en/${name}.html`).includes(text.split(" [")[0].split("\n")[0]), name);
  }
});

test("a page that only has another text leaves the lists alone", () => {
  const { dir, page, edit } = site({
    "src/pages/news.html":
      "{{ layout main }}{{ each post in pages posts }}[{{ post.title }} {{ post.mood }}]{{ end }}",
    "src/pages/posts/a.md": "---\ndate: 2024-01-01\nmood: fine\n---\n# First\n\nText\n",
    "src/pages/posts/b.md": "---\ndate: 2025-01-01\ntitle: Second\nmood: fine\n---\nText\n",
  });
  const first = "---\ndate: 2024-01-01\nmood: fine\n---\n# First\n\n";
  build(dir);
  const steps = [
    ["posts/a.md", `${first}Another text\n`, 2, /\[Second fine\]\[First fine\]/],
    ["posts/a.md", `${first}Another text\n\n# Third\n`, 2, /\[Second fine\]\[First fine\]/],
    ["posts/a.md", first.replace("First", "1st"), 4, /\[Second fine\]\[1st fine\]/],
    ["posts/a.md", first.replace("fine", "good"), 4, /\[Second fine\]\[First good\]/],
    ["posts/a.md", first.replace("2024", "2026"), 4, /\[First fine\]\[Second fine\]/],
  ];
  for (const [file, text, count, list] of steps) {
    edit({ [`src/pages/${file}`]: text });
    assert.equal(made(build(dir)), count, text);
    assert.match(page("en/news.html"), list);
    assert.equal(made(build(dir)), 0, "and then nothing is left to make");
  }
  edit({ "src/pages/posts/c.md": "New\n" });
  build(dir);
  assert.match(page("fr/news.html"), /\[.*c \]/);
});

test("the template language", () => {
  const { dir, page } = site({
    "src/pages/tags.html": [
      "{{ layout main }}{{ title = t hello name='Ana & Léa' }}",
      "<p>{{ t hello name='<b>' }}|{{ raw t hello name='<b>' }}|{{ t only }}|{{ locale }}|{{ direction }}</p>",
      "<p>{{ each l in languages }}{{ if l == locale }}[{{ upper l }}]{{ else }}{{ here l }}{{ end }}{{ end }}</p>",
      "<p>{{ each item in menu }}{{ item.title }}:{{ item.path }}{{ end }}|{{ url about }}|{{ full page.path }}|{{ page.key }}</p>",
      "<p>{{ if page.key != 'tags' }}no{{ else }}yes{{ end }}{{ include part }}</p>",
    ].join("\n"),
    "src/partials/part.html": "({{ 'text' }})",
  });
  build(dir);
  assert.equal(
    page("fr/tags.html"),
    "<title>Bonjour Ana &amp; Léa</title><p>Bonjour &lt;b&gt;|Bonjour <b>|English|fr|ltr</p> <p>/en/tags[FR]</p> " +
      "<p>À propos:/fr/a-propos|/fr/a-propos|https://example.com/fr/tags|tags</p> <p>yes(text)</p>",
  );
});

test("links to a .md file lead to its page, whatever its name", () => {
  const { dir, page } = site({
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/index.md":
      "[a](Build%20%26%20deploy.md#x) [b](<Build & deploy.md>) [c](docs/How%3F.md) [d](/docs/How%3F.md) [e](gone.md)",
    "src/pages/Build & deploy.md": "# X",
    "src/pages/docs/How?.md": "[up](../Build%20&%20deploy.md)",
  });
  const { out } = build(dir);
  assert.match(out, /2 problems found:[^]*gone.html/);
  const hrefs = (html) => [...html.matchAll(/href="([^"]*)"/g)].map(([, href]) => href);
  assert.deepEqual(hrefs(page("en/index.html")), [
    "/en/Build%20&amp;%20deploy#x",
    "/en/Build%20&amp;%20deploy",
    "/en/docs/How%3F",
    "/en/docs/How%3F",
    "/en/gone.html",
  ]);
  assert.deepEqual(hrefs(page("en/docs/How?.html")), ["/en/Build%20&amp;%20deploy"]);
  assert.match(page("sitemap-en.xml"), /\/en\/Build%20&amp;%20deploy</);
});

test("images in Markdown are the ones with a hash, each from its own folder", () => {
  const { dir, page } = site({
    "src/layouts/main.html": '<img src="{{ asset /assets/images/one.svg }}">{{ raw body }}',
    "src/pages/index.md":
      "![a](/assets/images/a%20b/image.svg) ![c](/assets/images/c/image.svg#x) ![o](/assets/images/one.svg)",
    "src/assets/images/a b/image.svg": "<svg>1</svg>",
    "src/assets/images/c/image.svg": "<svg>2</svg>",
    "src/assets/images/one.svg": "<svg>3</svg>",
  });
  build(dir);
  const [top, a, c, one] = [...page("en/index.html").matchAll(/src="([^"]*)"/g)].map(
    ([, src]) => src,
  );
  assert.equal(page(a.slice(1)), "<svg>1</svg>");
  assert.match(c, /\.[0-9a-f]{8}\.svg#x$/);
  assert.equal(page(c.slice(1, -2)), "<svg>2</svg>");
  assert.equal(one, top);
  writeFileSync(join(dir, "src/assets/images/c/image.svg"), "<svg>new</svg>");
  build(dir);
  assert.match(page("en/index.html"), /image/);
  const again = [...page("en/index.html").matchAll(/src="([^"#]*)/g)].map(([, src]) => src);
  assert.equal(page(again[2].slice(1)), "<svg>new</svg>");
});

const docs = {
  "routes.config.json": JSON.stringify({
    basePath: { en: "", fr: "/fr" },
    routes: [
      { key: "index", path: { en: "/", fr: "/" }, title: { en: "Home", fr: "Accueil" } },
      {
        section: { en: "Guide & more", fr: "Guide" },
        pages: [
          { key: "First steps", title: "First" },
          {
            section: "Deeper",
            pages: [
              { key: "in/one", title: "One" },
              { key: "in/two", title: "Two" },
            ],
          },
          { key: "last", title: "Last" },
        ],
      },
      { key: "about", path: "/about", title: "About" },
    ],
  }),
  "src/pages/index.md": "# Hello",
  "src/pages/First steps.md": "# First",
  "src/pages/in/one.md": "# One",
  "src/pages/in/two.md": "# Two",
  "src/pages/last.md": "# Last",
  "src/pages/alone.md": "# Alone",
};

test("the navigation is sections, groups, and what is next", () => {
  const { dir, page } = site({
    ...docs,
    "src/layouts/main.html": `<p>{{ each tab in tabs }}[{{ tab.title }} {{ tab.path }}{{ if tab.title == nav.tab }} here{{ end }}]{{ end }}</p>
      <p>{{ if nav.section }}{{ each item in menu }}{{ if item.section == nav.section }}{{ if item.starts }}({{ item.starts }}){{ end }}{{ item.title }}{{ if item.key == page.key }}*{{ end }};{{ end }}{{ end }}{{ end }}</p>
      <p>{{ nav.section }}|{{ nav.group }}|{{ nav.title }}</p>
      {{ if nav.previous.path }}<a href="{{ nav.previous.path }}">{{ nav.previous.title }}</a>{{ end }}
      {{ if nav.next.path }}<a href="{{ nav.next.path }}">{{ nav.next.title }}</a>{{ end }}{{ raw body }}`,
  });
  assert.doesNotMatch(build(dir).out, /problem/);
  if (program.endsWith("-check")) assert.match(build(dir, "--all").out, /14 of them by a plan/);
  const two = page("in/two.html");
  assert.match(two, /\[Home \/\]\[Guide &amp; more \/First%20steps here\]\[About \/about\]/);
  assert.match(two, /<p>First;\(Deeper\)One;Two\*;Last;<\/p>/);
  assert.match(two, /<p>Guide &amp; more\|Deeper\|Two<\/p>/);
  assert.match(two, /<a href="\/in\/one">One<\/a> <a href="\/last">Last<\/a>/);
  assert.match(page("in/one.html"), /<a href="\/First%20steps">First<\/a>/);
  assert.match(
    page("index.html"),
    /\[Home \/ here\].*<p><\/p> <p>\|\|Home<\/p> <a href="\/First%20steps">/,
  );
  assert.match(page("about.html"), /\[About \/about here\].*<a href="\/last">Last<\/a> <h1/);
  assert.match(page("alone.html"), /<p><\/p> <p>\|\|<\/p> <h1/);
  assert.match(page("fr/in/two.html"), /\[Accueil \/fr\/\]\[Guide \/fr\/First%20steps here\]/);
});

test("toc links to the headings, in lists of their level", () => {
  const { dir, page } = site({
    "src/layouts/main.html":
      "<nav>{{ if toc }}<b>On this page</b>{{ raw toc }}{{ end }}</nav>{{ raw body }}",
    "src/pages/about.md":
      "# Title\n\n### Deep\n\n## A `b` [c](/en/x)  d & e\n\n### One\n\n### Two\n\n## Last\n\n> ## In a quote\n",
    "src/pages/x.md": "text",
  });
  build(dir);
  assert.match(
    page("en/about.html"),
    /<nav><b>On this page<\/b><ul><li><a href="#deep">Deep<\/a><\/li><li><a href="#a-b-c--d--e">A <code>b<\/code> c d &amp; e<\/a><ul><li><a href="#one">One<\/a><\/li><li><a href="#two">Two<\/a><\/li><\/ul><\/li><li><a href="#last">Last<\/a><\/li><li><a href="#in-a-quote">In a quote<\/a><\/li><\/ul><\/nav>/,
  );
  assert.match(page("en/x.html"), /<nav><\/nav>/);
});

test("without raw, toc is text", () => {
  const { dir, page } = site({
    "src/layouts/main.html": "<p>{{ toc }}</p>{{ raw body }}",
    "src/pages/about.md": "## One\n",
  });
  build(dir);
  assert.match(page("en/about.html"), /<p>&lt;ul&gt;&lt;li&gt;&lt;a href=.*&lt;\/ul&gt;<\/p>/);
});

test("notes are HTML around Markdown", () => {
  const { dir, page } = site({
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/about.md": [
      '!!! warning "Old & <new>"',
      "",
      "    Some *text*",
      "",
      "    ```sh",
      "    !!! note",
      "    ```",
      "",
      "    ??? question",
      "",
      "        - inner",
      "after",
      "",
      '???+ tip ""',
      "    open",
      "",
      "- item",
      "",
      "    !!! info",
      "        in a list",
      "",
      "> [!NOTE]",
      "> **said**",
      ">",
      "> - so",
      "",
      "> [!other]",
      "",
      "!!!not a note",
      "",
      "```",
      "!!! note",
      "```",
    ].join("\n"),
  });
  build(dir);
  const html = page("en/about.html");
  for (const part of [
    /<div class="admonition warning"> <p class="admonition-title">Old &amp; &lt;new&gt;<\/p> <p>Some <em>text<\/em><\/p> <pre><code class="language-sh">!!! note\n<\/code><\/pre> <details class="admonition question"> <summary>Question<\/summary> <ul> <li>inner<\/li> <\/ul> <\/details> <\/div> <p>after<\/p>/,
    /<details class="admonition tip" open> <summary><\/summary> <p>open<\/p> <\/details>/,
    /<li> ?<p>item<\/p> <div class="admonition info"> <p class="admonition-title">Info<\/p> <p>in a list<\/p> <\/div> ?<\/li>/,
    /<div class="admonition note"> <p class="admonition-title">Note<\/p> <p><strong>said<\/strong><\/p> <ul> <li>so<\/li> <\/ul> <\/div>/,
    /<blockquote> <p>\[!other\]<\/p> <\/blockquote> <p>!!!not a note<\/p> <pre><code>!!! note\n<\/code><\/pre>/,
  ])
    assert.match(html, part);
});

test("the search index has each page, and only reads those that changed", () => {
  const { dir, page, edit } = site({
    ...docs,
    "site.json": '{"search":true}',
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/in/one.md":
      'before\n\n# One\n\nA <b>b</b>old `c` &lt;d&gt;\n\n- x\n- y\n\n## "Two"\n\nend',
  });
  build(dir);
  const read = (l = "en") => JSON.parse(page(`search-${l}.json`));
  assert.equal(read().length, 7);
  assert.deepEqual(
    read().find(({ path }) => path === "/in/one"),
    {
      path: "/in/one",
      title: "One",
      section: "Guide & more",
      group: "Deeper",
      parts: [
        ["", "", "before"],
        ["one", "One", "A bold c <d> x y"],
        ["two", '"Two"', "end"],
      ],
    },
  );
  assert.equal(read("fr")[1].section, "Guide");
  edit({ "src/pages/in/two.md": "# Two\n\nnew" });
  assert.match(build(dir).out, /2 pages made/);
  const now = page("search-en.json");
  assert.match(now, /"new"/);
  build(dir, "--all");
  assert.equal(page("search-en.json"), now);
  rmSync(join(dir, "dist/search-en.json"));
  build(dir);
  assert.equal(page("search-en.json"), now);
  edit({ "site.json": "{}" });
  build(dir);
  assert.equal(existsSync(join(dir, "dist/search-en.json")), false);
});

test("a list in the frontmatter is a text", () => {
  const { dir, page } = site({
    "src/layouts/main.html": "{{ page.hide }}|{{ page.more }}{{ raw body }}",
    "src/pages/about.md": "---\nhide:\n  - toc\n  - nav\nmore: yes\n---\ntext",
  });
  build(dir);
  assert.match(page("en/about.html"), /^toc, nav\|yes/);
});

test("images and documents can be next to the pages", () => {
  const { dir, page } = site({
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/a/b.md":
      "![x](my%20pics/one.svg) [pdf](../two.pdf#p2) [abs](/two.pdf) [page](/about/#top) [no](draft.txt)",
    "src/pages/a/my pics/one.svg": "<svg>1</svg>",
    "src/pages/one.svg": "<svg>2</svg>",
    "src/pages/two.pdf": "pdf",
    "src/pages/a/draft.txt": "secret",
  });
  assert.match(build(dir).out, /2 problems[^]*draft.txt/);
  const links = [...page("en/a/b.html").matchAll(/(?:src|href)="([^"]*)"/g)].map(
    ([, link]) => link,
  );
  assert.equal(page(links[0].slice(1)), "<svg>1</svg>");
  assert.equal(page(links[1].slice(1, -3)), "pdf");
  assert.equal(links[1], `${links[2]}#p2`);
  assert.equal(links[3], "/en/about#top");
  assert.ok(!files(join(dir, "dist")).some((name) => /draft/.test(name)));
  assert.doesNotMatch(page("asset-manifest.json"), /pages/);
  writeFileSync(join(dir, "src/pages/a/my pics/one.svg"), "<svg>new</svg>");
  build(dir);
  assert.equal(page(/src="\/([^"]*)"/.exec(page("en/a/b.html"))[1]), "<svg>new</svg>");
});

test("spaces around parts that are left out", () => {
  const { dir, page } = site({
    "src/layouts/main.html": `<p>a {{ if page.no }} b {{ end }} c</p>
      {{ page.no }} {{ if page.yes }} {{ page.yes }} {{ end }} {{ each x in languages }} <i>{{ x.code }}</i> {{ end }} <b>e</b>
      {{ raw body }} {{ if page.no }}x{{ end }} `,
    "src/pages/about.md": "---\nyes: y\n---\ntext",
  });
  const { out } = build(dir);
  if (program.endsWith("-check")) assert.match(out, /2 of them by a plan/);
  assert.equal(page("en/about.html"), "<p>a c</p> y <i>en</i> <i>fr</i> <b>e</b> <p>text</p>");
});

test("spaces in a tag stay, also after a condition", () => {
  const { dir, page } = site({
    "src/layouts/main.html": `<p  {{ if page.yes }} a="1"{{ end }} b>{{ raw body }}</p>`,
    "src/pages/about.md": "---\nyes: y\n---\ntext",
  });
  assert.equal(build(dir).status, 0);
  assert.equal(page("en/about.html"), '<p   a="1" b><p>text</p> </p>');
});

test("code gets colours, and keeps its text", () => {
  const code = (language, text) => `\`\`\`${language}\n${text}\n\`\`\`\n`;
  const { dir, page } = site({
    "site.json": '{"highlight":true}',
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/about.md":
      code(
        "js",
        'const a = "x\\"y"; // it\'s <1>\nlet url = `a\nb` + 12.5 /* if */ x.for https://a',
      ) +
      "\n[one](/en/index) \\* x\n\n" +
      code("bash", "if true; then # no\n  docker-if $# 'a b' && echo \"$X\n2\"\nfi") +
      "\n[two](/en/index)\n\n" +
      code("yaml", '- on: true\n  a.b/c: "x: y" # z\n  url: http://x') +
      code("json", '{"a": "b", "c": [1, null]}') +
      code("python", 'def f():\n  """ if\n  """\n  return None') +
      code("html", '<a href="x">if</a><!-- b -->') +
      code("unknown", "if 1"),
    "src/pages/fast.md": `[one](/en/index)\n\n${code("js", "return 1")}\n[two](/en/index) and \`if\`\n`,
  });
  build(dir);
  const html = page("en/about.html");
  for (const part of [
    '<span class="k">const</span> a = <span class="s">&quot;x\\&quot;y&quot;</span>; <span class="c">// it\'s &lt;1&gt;</span>\n<span class="k">let</span> url = <span class="s">`a\nb`</span> + <span class="n">12.5</span> <span class="c">/* if */</span> x.for https://a',
    '<span class="k">if</span> true; <span class="k">then</span> <span class="c"># no</span>\n  docker-if $# <span class="s">\'a b\'</span> &amp;&amp; <span class="k">echo</span> <span class="s">&quot;$X\n2&quot;</span>\n<span class="k">fi</span>',
    '- <span class="k">on</span>: <span class="k">true</span>\n  <span class="k">a.b/c</span>: <span class="s">&quot;x: y&quot;</span> <span class="c"># z</span>\n  <span class="k">url</span>: http://x',
    '{<span class="k">&quot;a&quot;</span>: <span class="s">&quot;b&quot;</span>, <span class="k">&quot;c&quot;</span>: [<span class="n">1</span>, <span class="k">null</span>]}',
    '<span class="k">def</span> f():\n  <span class="s">&quot;&quot;&quot; if\n  &quot;&quot;&quot;</span>\n  <span class="k">return</span> <span class="k">None</span>',
    '&lt;<span class="k">a</span> href=<span class="s">&quot;x&quot;</span>&gt;if&lt;/<span class="k">a</span>&gt;<span class="c">&lt;!-- b --&gt;</span>',
    '<code class="language-unknown">if 1\n',
    '<a href="/en/index">one</a>',
    '<a href="/en/index">two</a>',
  ])
    assert.ok(html.replaceAll("&#39;", "'").includes(part), `${part}\n\nis not in\n\n${html}`);
  assert.equal(
    page("en/fast.html"),
    '<p><a href="/en/index">one</a></p> <pre><code class="language-js"><span class="k">return</span> <span class="n">1</span>\n</code></pre> <p><a href="/en/index">two</a> and <code>if</code></p>',
  );
});

test("flowcharts are drawn, and other diagrams stay code", () => {
  const { dir, page } = site({
    "site.json": '{"diagrams":true}',
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/about.md":
      '```mermaid\ngraph LR\n  a[One] -->|yes| b{Two & 3}\n```\n\n[x](/en/about)\n\n```mermaid\npie\n  "a": 1\n```\n',
  });
  const { status, out } = build(dir);
  assert.equal(status, 0);
  assert.match(out, /a diagram in src\/pages\/about.md stays code/);
  const html = page("en/about.html");
  assert.match(
    html,
    /<div class="diagram" style="overflow-x:auto"><svg [^>]*aria-label="One → yes: Two &amp; 3"/,
  );
  assert.match(
    html,
    />One<\/text>.*>Two &amp; 3<\/text>.*>yes<\/text><\/svg><\/div> <p><a href="\/en\/about">x<\/a>/,
  );
  assert.match(html, /<pre><code class="language-mermaid">pie\n/);
});

test("pages can be folders", () => {
  const { dir, page, edit } = site({
    ...docs,
    "site.json": '{"siteUrl":"https://x.y"}',
    "src/layouts/main.html": "<a href='{{ nav.next.path }}'>{{ page.path }}</a>{{ raw body }}",
    "src/pages/in/one.md": "[a](two.md#top) [b](../First%20steps) [c](/about) [d](/)",
  });
  build(dir);
  assert.ok(existsSync(join(dir, "dist/in/one.html")));
  edit({ "site.json": '{"siteUrl":"https://x.y","folders":true}' });
  assert.doesNotMatch(build(dir).out, /problem/);
  assert.ok(!existsSync(join(dir, "dist/in/one.html")));
  assert.equal(
    page("in/one/index.html"),
    '<a href=\'/in/two/\'>/in/one/</a><p><a href="/in/two/#top">a</a> <a href="/First%20steps/">b</a> <a href="/about/">c</a> <a href="/">d</a></p>',
  );
  assert.ok(
    existsSync(join(dir, "dist/index.html")) && existsSync(join(dir, "dist/fr/index.html")),
  );
  assert.ok(existsSync(join(dir, "dist/First steps/index.html")));
  assert.match(page("sitemap-en.xml"), /https:\/\/x\.y\/in\/one\//);
});

test("redirects are pages at the old address", () => {
  const { dir, page, edit } = site({
    "site.json":
      '{"redirects":{"/old":"/en/about#a","/a b/":"https://x.y/?a=1&b","/gone":"/en/nowhere"}}',
    "src/layouts/main.html": "{{ raw body }}",
  });
  assert.match(
    build(dir).out,
    /1 problem[^]*\/en\/nowhere does not exist: a redirect in site.json/,
  );
  assert.match(page("old.html"), /url=\/en\/about#a"><\/noscript><a href="\/en\/about#a">/);
  assert.match(page("a b/index.html"), /href="https:\/\/x\.y\/\?a=1&amp;b"/);
  edit({ "site.json": '{"redirects":{"/old/":"/en/about"}}' });
  build(dir);
  assert.ok(
    !existsSync(join(dir, "dist/old.html")) && existsSync(join(dir, "dist/old/index.html")),
  );
  edit({ "site.json": '{"redirects":{"/en/about":"/en/"}}' });
  const { status, out } = build(dir);
  assert.equal(status, 1);
  assert.match(out, /there is a page at \/en\/about/);
});

test("new --docs makes a documentation site without problems", () => {
  const dir = join(work, "new-docs");
  const made = spawnSync(program, ["new", "--docs", dir], { encoding: "utf8" });
  assert.match(made.stdout, /A documentation site/);
  const { status, out } = build(dir);
  assert.equal(status, 0);
  assert.doesNotMatch(out, /problem/);
  const html = readFileSync(join(dir, "dist/writing/notes/index.html"), "utf8");
  assert.match(html, /<strong>Writing<\/strong> <a href="\/writing\/pages\/">/);
  assert.match(html, /aria-current="page">Notes, code and tables/);
  assert.match(html, /<span class="k">def<\/span>/);
});

test("only pages with a link to nothing are made again, until it leads somewhere", () => {
  const { dir, edit } = site({
    "src/layouts/main.html": "{{ raw body }}",
    "src/pages/a.en.md": "[x](/en/gone) [y](/en/gone)",
    "src/pages/b.en.md": "[x](/en/gone)",
    "src/pages/c.en.md": "text",
  });
  build(dir);
  for (let i = 0; i < 2; i++) {
    const { out } = build(dir);
    assert.match(
      out,
      /1 problem found:\n +\/en\/gone does not exist: linked from a.en.md and 1 more/,
    );
    assert.match(out, /^2 pages made/m);
  }
  edit({ "src/pages/a.en.md": "text" });
  assert.match(build(dir).out, /linked from b.en.md\n2 pages made/);
  assert.match(build(dir).out, /linked from b.en.md\n1 pages made/);
  edit({ "src/pages/gone.en.md": "here" });
  assert.doesNotMatch(build(dir).out, /problem/);
  assert.match(build(dir).out, /^0 pages made/m);
});

test("reports missing translations; `checks` can make that an error", () => {
  const { dir, edit } = site({ "src/layouts/main.html": "{{ t only }}{{ t nope }}" });
  const result = build(dir);
  assert.match(result.out, /3 problems found:/);
  assert.match(
    result.out,
    /src\/data\/fr.json has no "only": src\/layouts\/main.html shows the "en" text/,
  );
  assert.match(
    result.out,
    /src\/data\/en.json has no "nope": src\/layouts\/main.html shows the key/,
  );
  assert.equal(result.status, 0);
  edit({ "site.json": '{ "checks": "error" }' });
  assert.equal(build(dir).status, 1);
});

test("mistakes are told, with the file", () => {
  for (const [template, message] of [
    ["{{ if x }}", /src\/layouts\/main.html: an {{ if }} or {{ each }} has no {{ end }}/],
    ["{{ x", /src\/layouts\/main.html: {{ is not closed/],
    ["{{ nothing }}", /src\/layouts\/main.html: there is no "nothing"/],
    ["{{ url nothing }}", /there is no page "nothing"/],
    ["{{ include nothing }}", /there is no src\/partials\/nothing.html/],
    ["{{ layout main }}", /layouts are inside each other/],
    ["{{ asset /assets/styles/x.css }}", /there is no asset/],
    ["{{ end }}", /{{ end }} ends nothing/],
    ["{{ each x of pages }}{{ end }}", /{{ each x in … }} expected/],
    ["{{ each x in pages }}{{ else }}{{ end }}", /{{ each }} has no {{ else }}/],
    ["{{ each x in title }}{{ end }}", /{{ each }} goes through languages.*not "title"/],
    ["{{ each x in menu }}{{ x }}{{ end }}", /x is a page, not a text: {{ x.title }} is its title/],
    ["{{ here xx }}", /there is no language "xx"/],
    ["{{ nav.x }}", /nav has no "x"/],
    ["{{ t hello name }}", /name='value' expected/],
    ["{{ url title }}", /title/],
    ["{{ body with box in 'x' }}", /{{ body with box in 'x' }} is not understood/],
    ["{{ title title }}", /is not understood/],
  ]) {
    const result = build(site({ "src/layouts/main.html": template }).dir);
    assert.equal(result.status, 1, template);
    assert.match(result.out, message);
  }
  const routes = (value) => ({ "routes.config.json": JSON.stringify(value) });
  const basePath = { en: "/en", fr: "/fr" };
  const about = { key: "about", path: { en: "/about", fr: "/a" } };
  const settings = (value) => ({ "site.json": JSON.stringify(value) });
  for (const [changes, message] of [
    [
      { "src/partials/a.html": "{{ include a }}", "src/layouts/main.html": "{{ include a }}" },
      /include each other/,
    ],
    [
      { "src/pages/about.html": "x" },
      /src\/pages\/about\.\w+: there is a .md and a .html for this page/,
    ],
    [{ "src/pages/about.md": "---\nwrong\n---\n" }, /about.md: this is not `name: value`: "wrong"/],
    [{ "src/data/en.json": '{"a" 1}' }, /src\/data\/en.json is not valid JSON near "}"/],
    [{ "src/data/en.json": '{"a": 1} x' }, /en.json is not valid JSON/],
    [{ "src/data/en.json": '{"a": "b' }, /en.json is not valid JSON/],
    [{ "src/data/en.json": '{"a": "\\x"}' }, /en.json is not valid JSON/],
    [{ "src/data/en.json": "[".repeat(200) }, /en.json is not valid JSON/],
    [settings({ redirects: { "/old": 1 } }), /a redirect is "\/old": "\/new"/],
    [settings({ redirects: { "/en/about": "/en" } }), /there is a page at \/en\/about/],
    [routes({ routes: [about] }), /routes.config.json has no basePath/],
    [routes({ basePath, routes: [{ pages: [about] }] }), /`pages` needs a `section`/],
    [
      routes({
        basePath,
        routes: [{ section: "a", pages: [{ section: "b", pages: [{ section: "c", pages: [] }] }] }],
      }),
      /sections are at most two levels deep/,
    ],
  ]) {
    const result = build(site(changes).dir);
    assert.equal(result.status, 1, JSON.stringify(changes));
    assert.match(result.out, message);
  }
  for (const [args, message] of [
    [["preview", site({}).dir], /there is no dist here/],
    [["preview", site({}).dir, "--port", "70000"], /70000 is no port/],
    [["preview", site({}).dir, "--port", "8x"], /8x is no port/],
    [[work], /there is no routes.config.json here/],
  ]) {
    const { status, stderr } = spawnSync(program, args, { encoding: "utf8", timeout: 20000 });
    assert.equal(status, 1, args.join(" "));
    assert.match(stderr, message);
  }
  // `new` leaves a folder with files as it is
  const full = site({}).dir;
  const before = files(full);
  const { status, stderr } = spawnSync(program, ["new", full], { encoding: "utf8" });
  assert.equal(status, 1);
  assert.match(stderr, /has files already/);
  assert.deepEqual(files(full), before);
  const { dir } = site({ "src/pages/about.md": "---\ntags: &a b\n---\n" });
  assert.match(build(dir).out, /src\/pages\/about.md: this value is not supported/);
});

test("stylesheets come after those they import, and get a hash", () => {
  const { dir, page } = site({
    "src/assets/css/site.css": '@import url("parts/base.css");\nb { color: red; }\n',
    "src/assets/css/parts/base.css": "a  { color : blue }\n",
    "src/layouts/main.html":
      "{{ asset /assets/styles/site.css }} {{ raw inline /assets/styles/site.css }}",
  });
  build(dir);
  const [path, css] = page("en/about.html").split(" ", 2);
  assert.match(path, /^\/assets\/styles\/site\.[0-9a-f]{8}\.css$/);
  assert.match(page(path), /^a.*blue}b{color:red}$/);
  assert.ok(page("en/about.html").includes(css));
});

test("scripts lose comments and spare spaces, or stay as they are", () => {
  const { dir, page } = site({
    "src/assets/js/a.js":
      "// one\nconst a = 1; /* two */\n\n  if (a) { alert( 'x  y' + `z  ${a}` ) }\n",
    "src/assets/js/b.js": "// one\nif (a) /b/.test(c)\n",
    "src/layouts/main.html": "{{ asset /assets/js/a.js }} {{ asset /assets/js/b.js }} ",
  });
  build(dir);
  const [a, b] = page("en/about.html").split(" ");
  assert.equal(page(a), "const a=1;\nif(a){alert('x  y' + `z  ${a}`)}");
  assert.equal(page(b), "// one\nif (a) /b/.test(c)\n");
});

test("a value without quotes may be empty", { skip: !program.endsWith("-check") }, () => {
  const { dir } = site({
    "src/layouts/main.html": '<a href={{ page.x }}\n"y>\n\n{{ page.key }}\n\n</a>{{ raw body }}',
  });
  assert.equal(build(dir).status, 0); // it makes the pages both ways
});

test("a link with a quote too many is read once", { skip: !program.endsWith("-check") }, () => {
  const { dir, page } = site({
    "src/layouts/main.html": '<a href="/fsrc="age/x">{{ raw body }}</a>',
  });
  assert.equal(build(dir).status, 0);
  assert.match(page("en/about.html"), /href="\/en\/fsrc="age\/x"/);
});

test("new makes a site, build fills it and preview serves that", async (t) => {
  const dir = join(work, "new");
  const run = (...args) => spawnSync(program, args, { encoding: "utf8" });
  assert.equal(run("new", dir).status, 0);
  for (const name of files(join(root, "starter")))
    assert.deepEqual(
      readFileSync(join(dir, name)),
      readFileSync(join(root, "starter", name)),
      name,
    );
  assert.match(run("new", dir).stderr, /has files already/);
  assert.match(run("preview", dir).stderr, /there is no dist/);
  assert.equal(build(dir).status, 0);
  const server = spawn(program, ["preview", dir, "--port", "0"]);
  t.after(() => server.kill());
  const url = /http:\S+/.exec(await new Promise((done) => server.stdout.once("data", done)))[0];
  const page = await fetch(`${url}/en/`);
  assert.equal(await page.text(), readFileSync(join(dir, "dist/en/index.html"), "utf8"));
  assert.equal((await fetch(`${url}/.plumelet/events`)).status, 404);
  for (const args of [["--what"], ["new"], ["a", "b"]]) assert.equal(run(...args).status, 2);
  assert.match(run("--help").stdout, /plumelet new my-site/);
});

test("a .webp that there is not is the image itself", async () => {
  const photo = await picture(400, "jpeg");
  const { dir, page, edit } = site({
    "site.json": '{ "images": false }',
    "src/assets/images/trip/sea.jpg": photo,
    "src/layouts/main.html": "{{ asset /assets/images/sea.webp }} {{ raw body }}",
    "src/pages/about.md": "![Sea](/assets/images/trip/sea.webp)\n",
  });
  const { status, out } = build(dir);
  assert.equal(status, 0, out);
  assert.doesNotMatch(out, /problem/);
  const [name] = files(join(dir, "dist/assets/images"));
  const path = `/assets/images/${name}`;
  assert.match(name, /^sea\.\w{8}\.jpg$/);
  assert.equal(page("en/about.html"), `${path} <p><img src="${path}" alt="Sea"></p>`);
  // One made by hand comes first, wherever it is
  edit({ "src/assets/images/sea.webp": await picture(10, "webp") });
  assert.equal(build(dir).status, 0);
  assert.match(page("en/about.html"), /^\/assets\/images\/sea\.\w{8}\.webp /);
});

test(
  "dev does not wait for images, and the next build makes them smaller",
  { skip: program.endsWith("-dev") },
  async () => {
    const photo = await picture(400, "jpeg");
    const { dir, page, edit } = site({
      "src/assets/images/sea.jpg": photo,
      "src/pages/about.md": "![Sea](/assets/images/sea.webp)\n",
    });
    const dev = async (change) => {
      const server = spawn(program, ["dev", dir, "--port", "0"]);
      let out = "";
      const until = (pattern) =>
        new Promise((done, fail) => {
          const look = () => pattern.test(out) && done(out);
          server.stdout.on("data", (data) => ((out += data), look()));
          server.on("exit", () => fail(new Error(out)));
          look();
        });
      await until(/http:\S+/);
      if (change) {
        edit(change);
        await until(/pages made[^]*pages made/);
      }
      const ended = new Promise((done) => server.on("exit", done));
      server.kill();
      await ended;
      return out;
    };
    const image = () => /src="([^"]*)"/.exec(page("en/about.html"))[1];
    const shown = () => readFileSync(join(dir, "dist", image()));

    assert.match(await dev(), /1 image stays as it is/);
    assert.match(image(), /\.jpg$/);
    assert.deepEqual(shown(), photo);
    // Again, and with a change of a page: nothing to tell
    assert.doesNotMatch(await dev({ "src/pages/new.md": "# New\n" }), /image|problem/);
    assert.deepEqual(shown(), photo);

    assert.match(build(dir).out, /1 image made smaller/);
    assert.match(image(), /\.webp$/);
    assert.equal((await sharp(shown()).metadata()).format, "webp");
    const jpeg = files(join(dir, "dist/assets/images")).find((name) => name.endsWith(".jpg"));
    assert.ok(readFileSync(join(dir, "dist/assets/images", jpeg)).length < photo.length);
    assert.match(build(dir).out, /^0 pages made/m);

    // What is made smaller already is so in dev too
    assert.doesNotMatch(await dev(), /stays|[1-9]\d* pages made/);
    assert.match(image(), /\.webp$/);
    // Until it is another image
    const other = await picture(300, "jpeg");
    assert.match(await dev({ "src/assets/images/sea.jpg": other }), /1 image stays as it is/);
    assert.deepEqual(shown(), other);
    const result = build(dir).out;
    assert.match(result, /1 image made smaller/);
    // The same as a build of nothing
    const before = files(join(dir, "dist")).map((name) => [name, page(name)]);
    rmSync(join(dir, "dist"), { recursive: true });
    rmSync(join(dir, ".plumelet"), { recursive: true });
    build(dir);
    assert.deepEqual(
      files(join(dir, "dist")).map((name) => [name, page(name)]),
      before,
    );
  },
);

// As a photo: with a flat color, a smaller size is no use
const photo = (width, height) =>
  sharp(
    Buffer.from({ length: width * height * 3 }, (_, i) => {
      const [x, y] = [((i / 3) | 0) % width, (i / 3 / width) | 0];
      return 128 + 60 * Math.sin(x / 9 + (i % 3)) + 50 * Math.cos(y / 7 + x / 31);
    }),
    { raw: { width, height, channels: 3 } },
  )
    .jpeg({ quality: 95 })
    .toBuffer();

test(
  "large images in Markdown come in several sizes",
  { skip: program.endsWith("-dev") },
  async () => {
    const settings = JSON.parse(readFileSync(join(root, "starter/site.json"), "utf8"));
    const { dir, page, edit } = site({
      "site.json": JSON.stringify({ ...settings, imageWidth: 700, imageDimensions: false }),
      "src/layouts/main.html":
        '<img src="x.png" srcset="{{ srcset /assets/images/big.webp }}">{{ srcset /assets/images/small.jpg }}|{{ raw body }}',
      "src/pages/about.md": [
        "![Big](/assets/images/big.jpg 'a > b') ![Small](/assets/images/small.webp) ![Beside](in/my%20sea.jpg)",
        "",
        '<img src="/assets/images/big.webp" srcset="mine"> <img width="5" src="/assets/images/big.webp">',
        "",
        '`` <img src="/assets/images/big.webp"> ``',
      ].join("\n"),
      "src/pages/in/my sea.jpg": await photo(700, 60),
      "src/assets/images/big.jpg": await photo(1600, 100),
      "src/assets/images/small.jpg": await photo(500, 60),
    });
    assert.match(build(dir).out, /^3 images made smaller/m);
    const html = page("en/about.html");
    const [top, big, small, beside, mine, wide] = html.match(/<img .*?[^ab ]>/g);
    const set = /srcset="([^"]*)"/.exec(top)[1];
    assert.match(
      set,
      /^\/assets\/images\/big-480\.(\w{8})\.webp 480w, \/assets\/images\/big-800\.\1\.webp 800w, \/assets\/images\/big-1200\.\1\.webp 1200w, \/assets\/images\/big\.\1\.webp 1600w$/,
    );
    assert.ok(big.includes(` srcset="${set}" sizes="(min-width: 700px) 700px, 100vw"`), big);
    assert.match(big, /title="a (>|&gt;) b"/);
    assert.match(small, /^<img src="[^"]*\.webp" alt="Small">$/);
    assert.match(beside, /my%20sea-480\.\w{8}\.webp 480w, [^ ]*my%20sea\.\w{8}\.webp 700w"/);
    assert.match(mine, /webp" srcset="mine">$/);
    assert.ok(wide.includes(set) && !wide.includes("height"), wide);
    assert.match(html, /<code>&lt;img src=("|&quot;)\/assets\/images\/big\.webp\1&gt;<\/code>/);
    assert.match(html, /webp 1600w"> ?\|/);
    const sizes = [...`${set}, ${/srcset="([^"]*)"/.exec(beside)[1]}`.matchAll(/(\/\S+) (\d+)w/g)];
    assert.equal(sizes.length, 6);
    for (const [, path, width] of sizes) {
      const file = readFileSync(join(dir, "dist", decodeURIComponent(path)));
      assert.equal((await sharp(file).metadata()).width, +width);
    }

    // What is gone is made again, from the cache
    const before = files(join(dir, "dist")).sort();
    rmSync(join(dir, "dist", decodeURIComponent(sizes[5][1])));
    rmSync(join(dir, "dist", sizes[0][1]));
    assert.doesNotMatch(build(dir).out, /smaller/);
    assert.deepEqual(files(join(dir, "dist")).sort(), before);

    edit({ "site.json": JSON.stringify({ ...settings, imageDimensions: true }) });
    assert.match(build(dir).out, /^[1-9]\d* pages made/m);
    const again = page("en/about.html").match(/<img .*?[^ab ]>/g);
    assert.match(again[1], /672px, 100vw" width="1600" height="100" alt="Big"/);
    assert.match(again[2], /\.webp" width="500" height="60" alt="Small">$/);
    assert.match(again[3], /width="700" height="60" alt="Beside"/);
    assert.doesNotMatch(again[5], /height/, "it has a width already");

    // Smaller than before: the sizes go as well
    edit({ "src/assets/images/big.jpg": await photo(500, 60) });
    build(dir);
    assert.ok(!files(join(dir, "dist")).some((name) => /big-\d+/.test(name)));
    edit({ "site.json": JSON.stringify({ ...settings, images: false }) });
    build(dir);
    assert.doesNotMatch(page("en/about.html"), /480w/);
    edit({ "site.json": JSON.stringify({ ...settings, imageWidth: "wide" }) });
    assert.match(build(dir).out, /imageWidth is how wide/);
  },
);

const picture = (width, format) =>
  sharp({ create: { width, height: 90, channels: 3, background: "#c42" } })
    [format]()
    .toBuffer();

test(
  "images get smaller once, and are forgotten with their file",
  { skip: program.endsWith("-dev") },
  async () => {
    const { dir, page, edit } = site({
      "src/assets/images/trip/sea.jpg": await picture(400, "jpeg"),
      "src/assets/images/logo.png": await picture(300, "png"),
      "src/assets/images/logo.webp": await picture(10, "webp"),
      "src/assets/images/mark.svg": "<svg></svg>",
      "src/layouts/main.html":
        "{{ asset /assets/images/sea.webp }} {{ asset /assets/images/logo.webp }} {{ raw inline /assets/images/mark.svg }}",
    });
    const images = () =>
      files(join(dir, "dist/assets/images"))
        .map((name) => name.replace(/\w{8}/, "#"))
        .sort();
    assert.match(build(dir).out, /^2 images made smaller/m);
    assert.deepEqual(images(), [
      "logo.#.png",
      "logo.#.webp",
      "mark.#.svg",
      "sea.#.jpg",
      "sea.#.webp",
    ]);
    const [sea, logo, mark] = page("en/about.html").split(" ");
    assert.equal(mark, "<svg></svg>");
    assert.equal((await sharp(join(dir, "dist", sea)).metadata()).width, 400);
    assert.equal(
      (await sharp(join(dir, "dist", logo)).metadata()).width,
      10,
      "the one made by hand",
    );

    assert.doesNotMatch(build(dir).out, /smaller/);
    rmSync(join(dir, "dist"), { recursive: true });
    assert.doesNotMatch(build(dir).out, /smaller/, "from the cache");
    assert.equal(images().length, 5);
    edit({
      "src/assets/images/trip/sea.jpg": await picture(200, "jpeg"),
      "src/assets/images/bad.jpg": "no",
    });
    assert.match(build(dir).out, /bad.jpg: is no good image[^]*^1 image made smaller/m);
    assert.notEqual(page("en/about.html").split(" ")[0], sea);
    assert.deepEqual(images(), [
      "bad.#.jpg",
      "logo.#.png",
      "logo.#.webp",
      "mark.#.svg",
      "sea.#.jpg",
      "sea.#.webp",
    ]);
    edit({ "site.json": '{ "images": false }', "src/layouts/main.html": "" });
    assert.equal(build(dir).status, 0);
    assert.deepEqual(images(), [
      "bad.#.jpg",
      "logo.#.png",
      "logo.#.webp",
      "mark.#.svg",
      "sea.#.jpg",
    ]);
  },
);

test("dev serves the site, and pages reload after a change", async () => {
  const { dir, edit } = site({ "public/a b.txt": "hello", "src/pages/index.md": "# Home\n" });
  const server = spawn(program, ["dev", dir, "--port", "0"]);
  after(() => server.kill());
  let out = "";
  const url = await new Promise((resolve, reject) => {
    server.stdout.on("data", (data) => {
      out += data;
      const found = /http:\S+/.exec(out);
      if (found) resolve(found[0]);
    });
    server.on("exit", () => reject(new Error(out)));
  });
  const get = (path, options) => fetch(url + path, options);
  for (const path of ["/en/", "/en", "/en/index.html"])
    assert.match(await (await get(path)).text(), /Home.*EventSource/s);
  assert.equal(await (await get("/a%20b.txt?x")).text(), "hello");
  assert.equal((await get("/en/about")).headers.get("content-type"), "text/html; charset=utf-8");
  const missing = await get("/fr/nothing");
  assert.equal(missing.status, 404);
  assert.match(await missing.text(), /<html lang="fr">/);
  for (const path of ["/%2e%2e/site.json", "/..%2fsite.json", "/%00"])
    assert.equal((await get(path)).status, 404);
  assert.equal((await get("/en/", { method: "POST" })).status, 405);
  const { port } = new URL(url);
  const other = await new Promise((resolve) =>
    request({ port, path: "/en/", headers: { host: "evil.example" } }, (answer) =>
      resolve(answer.resume()),
    ).end(),
  );
  assert.equal(other.statusCode, 403);

  const events = (await get("/.plumelet/events")).body
    .pipeThrough(new TextDecoderStream())
    .getReader();
  edit({ "src/pages/about.md": "# Changed\n" });
  assert.equal((await events.read()).value, "data: changed\n\n");
  assert.match(await (await get("/en/about")).text(), /Changed/);
  edit({ "src/layouts/main.html": "{{ nothing }}" });
  assert.match(
    (await events.read()).value,
    /^data: error: src\/layouts\/main.html: there is no "nothing"\n\n$/,
  );
  edit({ "src/layouts/main.html": "fixed {{ raw body }}", "src/pages/new/page.md": "# New\n" });
  assert.match((await events.read()).value, /^data: changed/);
  edit({ "public/a b.txt": "hello again" });
  assert.match((await events.read()).value, /^data: reload/);
  edit({ "src/pages/new/page.md": "# In a new folder\n" });
  assert.match((await events.read()).value, /^data: changed/);
  assert.match(await (await get("/en/new/page")).text(), /fixed.*In a new folder/);
  // What is deleted in dist/ comes back with the next change
  rmSync(join(dir, "dist/en/about.html"));
  edit({ "src/pages/index.md": "# Home again\n" });
  assert.match((await events.read()).value, /^data: changed/);
  assert.equal((await get("/en/about")).status, 200);
});
