// Times a build of the same site with Plumelet and with other generators:
//
//   ./build.sh && node bench/compare.mjs <folder> [files] [tool…]
//
// Installs the tools in <folder> (needs npm, python3, git and cargo): the latest
// versions that are at least a week old. The results also go to
// <folder>/results.json. There are two sites, in the same plain layout:
//
// - [files] Markdown pages in English and as many in French, all different and
//   with a bit of everything, and links to both languages
// - the 4,000 posts of https://github.com/zachleat/bench-framework-markdown, all
//   paragraphs, in English, without those links. Not for the tools that need minutes for it.
//
// Syntax highlighting is off everywhere: Blades always does it, but not for "text". "First" starts without output or cache;
// "again" follows it with nothing changed; "edit" with one page changed.
import { execFileSync, spawnSync } from "node:child_process";
import {
  appendFileSync,
  existsSync,
  globSync,
  mkdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { cpus } from "node:os";
import { basename, dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

// The best of 3 runs, or of up to 15 while they take less than 3 seconds
const RUNS = { least: 3, most: 15, seconds: 3 };
const POSTS = {
  from: "https://github.com/zachleat/bench-framework-markdown",
  commit: "fbda1c16fdf9d06bc2a3d785207a05c5c7f3b148",
  count: 4000,
};
const [folder, count = "1000", ...only] = process.argv.slice(2);
if (!folder) throw new Error("usage: node bench/compare.mjs <folder> [files] [tool…]");
const root = resolve(folder);
const files = Number(count);
const plumelet = fileURLToPath(new URL("../build/plumelet", import.meta.url));
const pip = join(root, "python/bin");
const bin = (tool, name) => join(root, tool, "node_modules/.bin", name);

const words = { en: ["Page", "Some text", "Home"], fr: ["Page française", "Du texte", "Accueil"] };
const sample = (i, locale) => {
  const [title, text] = words[locale];
  const sections = Array.from(
    { length: 12 },
    (_, n) => `
## Section ${n} of ${i}

${text} ${i}.${n}, **bold**, a [link](https://example.com/${i}), \`code\` and a list:

- first item with *emphasis*
- second item, number ${n}

| Column | Value |
| ------ | ----- |
| a      | ${n}  |

\`\`\`text
const answer = ${i + n};
\`\`\`
`,
  );
  return { title: `${title} ${i}`, text: `\n# ${title} ${i}\n${sections.join("")}` };
};
const yaml = ({ title, text }) => `---\ntitle: ${title}\n---\n${text}`;
const toml = ({ title, text }, locale) =>
  `+++\ntitle = ${JSON.stringify(title)}\nlocale = "${locale}"\n+++\n${text}`;
const page = (title, body, en, fr, lang) =>
  `<!doctype html>
<html lang="${lang}">
<head><meta charset="utf-8"><title>${title}</title></head>
<body><nav><a href="${en}">English</a> <a href="${fr}">Français</a></nav>
<main>${body}</main><footer>Footer</footer></body>
</html>
`;

// Each tool: `pages(name, locale)` is where its Markdown goes, `files` the rest of
// the site, `clean` what "first" removes, `run` the build, and `install` how to
// get it, when npm or pip do not have it.
const tools = {
  Plumelet: {
    version: () => execFileSync(plumelet, ["--version"], { encoding: "utf8" }).trim(),
    pages: (name, l) => `src/pages/${name}.${l}.md`,
    files: {
      "src/layouts/main.html": page(
        "{{ title }}",
        "{{ raw body }}",
        "{{ here en }}",
        "{{ here fr }}",
        "{{ locale }}",
      ),
      "src/data/en.json": "{}",
      "src/data/fr.json": "{}",
      "site.json": `{"siteUrl":"https://example.com"}`,
      "routes.config.json": `{"basePath":{"en":"/en","fr":"/fr"},"routes":[]}`,
    },
    clean: ["dist", ".plumelet"],
    run: () => [plumelet],
    out: "dist",
  },
  Blades: {
    install: () => {
      const { versions } = JSON.parse(download("https://crates.io/api/v1/crates/blades"));
      const { num } = versions.find(
        (v) => !v.yanked && !v.num.includes("-") && new Date(v.created_at).toISOString() < before,
      );
      const args = ["install", "-q", "blades", "--version", num, "--locked", "--root", programs];
      if (!existsSync(join(programs, "bin/blades"))) execFileSync("cargo", args, quiet);
    },
    version: () => execFileSync(join(programs, "bin/blades"), ["version"], { encoding: "utf8" }),
    markdown: toml,
    pages: (name, l) => `content/${l}/${name}.md`,
    files: {
      "Blades.toml": `title = "Site"\nurl = "https://example.com"\nrss = false\natom = false\n`,
      "templates/page.html": page(
        "{{title}}",
        "{{content}}",
        "/en/{{slug}}.html",
        "/fr/{{slug}}.html",
        "{{locale}}",
      ),
      "templates/section.html": "<h1>Home</h1>",
    },
    clean: ["public", ".blades", ".bladestheme"],
    run: () => [join(programs, "bin/blades")],
    out: "public",
  },
  Zola: {
    install: () => {
      const from = "https://github.com/getzola/zola";
      const tags = execFileSync("git", ["ls-remote", "--tags", "--refs", from], {
        encoding: "utf8",
      });
      const versions = [...tags.matchAll(/v(\d+)\.(\d+)\.(\d+)$/gm)]
        .map(([tag, ...parts]) => ({ tag, order: parts.reduce((all, n) => all * 1000 + +n, 0) }))
        .sort((a, b) => b.order - a.order);
      for (const { tag } of versions.slice(0, 5)) {
        const url = `${from}/releases/download/${tag}/zola-${tag}-x86_64-unknown-linux-gnu.tar.gz`;
        const headers = execFileSync("curl", ["-fsSIL", url], { encoding: "utf8" });
        const date = /^last-modified: (.*)$/im.exec(headers)?.[1];
        if (!date || new Date(date).toISOString() > before) continue;
        execFileSync("tar", ["xzf", "-", "-C", join(programs, "bin"), "zola"], {
          input: download(url),
        });
        return;
      }
      throw new Error("no version is a week old");
    },
    version: () =>
      execFileSync(join(programs, "bin/zola"), ["--version"], { encoding: "utf8" }).slice(5),
    markdown: toml,
    pages: (name, l) => `content/${name}${l === "fr" ? ".fr" : ""}.md`,
    files: {
      "config.toml": `base_url = "https://example.com"\ndefault_language = "en"\n[languages.fr]\n`,
      "templates/page.html": page(
        "{{ page.title }}",
        "{{ page.content | safe }}",
        "/{{ page.slug }}/",
        "/fr/{{ page.slug }}/",
        "{{ lang }}",
      ),
      "templates/index.html": "<h1>Home</h1>",
    },
    clean: ["public"],
    run: () => [join(programs, "bin/zola"), "build"],
    out: "public",
  },
  "vite-ssr-i18n-basic": {
    npm: ["vite-ssr-i18n-basic", "vite"],
    pages: (name, l) => `src/pages/${name}.${l}.md`,
    files: {
      "src/layouts/main.eta": page(
        "<%= title %>",
        "<%~ body %>",
        "<%= getLocalizedUrl(page.key, 'en') %>",
        "<%= getLocalizedUrl(page.key, 'fr') %>",
        "<%= locale %>",
      ),
      "src/partials/none.eta": "",
      "src/data/en.json": "{}",
      "src/data/fr.json": "{}",
      "src/data/meta.json": "{}",
      "routes.config.json": `{"locales":["en","fr"],"basePath":{"en":"/en","fr":"/fr"},"routes":[]}`,
      "vite.config.js": `import { createMultiLocalePlugin } from "vite-ssr-i18n-basic";
const id = "virtual:site";
export default {
  plugins: [
    createMultiLocalePlugin({
      incremental: process.env.INCREMENTAL === "1",
    }),
    { name: "entry", resolveId: (i) => (i === id ? i : null), load: (i) => (i === id ? "" : null) },
  ],
  publicDir: false,
  build: { emptyOutDir: false, rollupOptions: { input: id } },
};`,
    },
    clean: ["dist", "node_modules/.vite"],
    run: ({ OURS }) => [bin("vite-ssr-i18n-basic", OURS ? "vite-ssr-i18n-basic" : "vite"), "build"],
    out: "dist",
  },
  Hugo: {
    pages: (name, l) => `content/${name}.${l}.md`,
    files: {
      "hugo.toml": `baseURL = "https://example.com/"
defaultContentLanguage = "en"
defaultContentLanguageInSubdir = true
disableKinds = ["taxonomy", "term", "rss", "section"]
[languages.en]
weight = 1
[languages.fr]
weight = 2
[markup.highlight]
codeFences = false
`,
      "layouts/_default/single.html": page(
        "{{ .Title }}",
        "{{ .Content }}",
        `/en/{{ .File.TranslationBaseName }}/`,
        `/fr/{{ .File.TranslationBaseName }}/`,
        "{{ .Language.Lang }}",
      ),
      "layouts/index.html": "<h1>Home</h1>",
    },
    clean: ["public", "resources", ".hugo_build.lock"],
    run: () => {
      // The program itself: the command that pip installs starts Python first
      const [hugo] = globSync("python/lib/python3*/site-packages/hugo/binaries/hugo", {
        cwd: root,
      });
      return [join(root, hugo), "--quiet"];
    },
    out: "public",
  },
  Eleventy: {
    npm: ["@11ty/eleventy"],
    pages: (name, l) => `src/${l}/${name}.md`,
    files: {
      "eleventy.config.js": `export default () => ({ markdownTemplateEngine: false, dir: { input: "src", output: "out" } });`,
      "src/src.json": `{"layout":"main.liquid"}`,
      "src/en/en.json": `{"lang":"en"}`,
      "src/fr/fr.json": `{"lang":"fr"}`,
      "src/_includes/main.liquid": page(
        "{{ title }}",
        "{{ content }}",
        "/en/{{ page.fileSlug }}/",
        "/fr/{{ page.fileSlug }}/",
        "{{ lang }}",
      ),
    },
    clean: ["out", ".cache"],
    run: () => [bin("Eleventy", "eleventy"), "--quiet"],
    out: "out",
  },
  Astro: {
    npm: ["astro"],
    pages: (name, l) => `content/${l}/${name}.md`,
    files: {
      "astro.config.mjs": `export default { markdown: { syntaxHighlight: false }, telemetry: false };`,
      "src/content.config.js": `import { defineCollection } from "astro:content";
import { glob } from "astro/loaders";
export const collections = { docs: defineCollection({ loader: glob({ pattern: "**/*.md", base: "./content" }) }) };`,
      "src/pages/[...slug].astro": `---
import { getCollection, render } from "astro:content";
export async function getStaticPaths() {
  return (await getCollection("docs")).map((entry) => ({ params: { slug: entry.id }, props: { entry } }));
}
const { entry } = Astro.props;
const [lang, name] = entry.id.split("/");
const { Content } = await render(entry);
---
${page("{entry.data.title}", "<Content />", "EN", "FR", "LANG")
  .replace('"EN"', "{`/en/${name}`}")
  .replace('"FR"', "{`/fr/${name}`}")
  .replace('"LANG"', "{lang}")}`,
    },
    clean: ["dist", ".astro", "node_modules/.astro", "node_modules/.vite"],
    run: () => [bin("Astro", "astro"), "build"],
    out: "dist",
  },
  VitePress: {
    npm: ["vitepress"],
    pages: (name, l) => `${l}/${name}.md`,
    files: {
      ".vitepress/config.js": `const escape = (s) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;");
export default {
  locales: { en: { label: "English", lang: "en" }, fr: { label: "Français", lang: "fr" } },
  markdown: { highlight: (code) => "<pre><code>" + escape(code) + "</code></pre>" },
};`,
      ".vitepress/theme/index.js": `import { h } from "vue";
import { Content, useData } from "vitepress";
export default {
  Layout: {
    setup() {
      const { page } = useData();
      const link = (lang) => "/" + page.value.relativePath.replace(/^../, lang).replace(/md$/, "html");
      return () => [
        h("nav", [h("a", { href: link("en") }, "English"), " ", h("a", { href: link("fr") }, "Français")]),
        h("main", h(Content)),
        h("footer", "Footer"),
      ];
    },
  },
};`,
    },
    clean: [".vitepress/dist", ".vitepress/cache"],
    run: () => [bin("VitePress", "vitepress"), "build"],
    out: ".vitepress/dist",
  },
  Zensical: {
    pages: (name, l) => `docs/${l}/${name}.md`,
    files: {
      "docs/index.md": "# Home\n",
      "zensical.toml": `[project]\nsite_name = "Site"\nsite_url = "https://example.com/"\n`,
    },
    clean: ["site", ".cache"],
    run: () => [join(pip, "zensical"), "build"],
    out: "site",
  },
};

const programs = join(root, "programs");
mkdirSync(join(programs, "bin"), { recursive: true });
const download = (url) =>
  execFileSync("curl", ["-fsSL", "--retry", "3", "-A", "plumelet-bench", url], {
    maxBuffer: 1 << 28,
  });
const quiet = { stdio: ["ignore", "ignore", "inherit"] };
const names = Object.keys(tools).filter((name) => only.length === 0 || only.includes(name));

// Leaves time to find out about a bad release
const before = new Date(Date.now() - 7 * 24 * 3600 * 1000).toISOString();
const PYTHON_TOOLS = ["zensical", "hugo"];
if (names.some((name) => PYTHON_TOOLS.includes(name.toLowerCase())) && !existsSync(pip)) {
  mkdirSync(root, { recursive: true });
  const run = (...args) => execFileSync(join(pip, "python"), ["-m", "pip", ...args], quiet);
  execFileSync("python3", ["-m", "venv", join(root, "python")], quiet);
  run("install", "-q", "--upgrade", "pip>=26"); // for --uploaded-prior-to
  run("install", "-q", "--uploaded-prior-to", before, ...PYTHON_TOOLS);
}

const versionOf = (name) => {
  const tool = tools[name];
  if (tool.version) return tool.version().trim().split(" ").at(-1);
  if (tool.npm) {
    const file = join(root, name, "node_modules", tool.npm[0], "package.json");
    return JSON.parse(readFileSync(file, "utf8")).version;
  }
  const args = ["-m", "pip", "show", name.toLowerCase()];
  const info = execFileSync(join(pip, "python"), args, { encoding: "utf8" });
  return /^Version: (.*)$/m.exec(info)[1];
};

const write = (path, content) => {
  mkdirSync(dirname(path), { recursive: true });
  writeFileSync(path, content);
};

const install = (name) => {
  const tool = tools[name];
  const dir = join(root, name);
  write(join(dir, "package.json"), `{ "private": true, "type": "module" }`);
  tool.install?.();
  if (tool.npm) {
    // Ours may be younger than a week: as a file, `before` does not go for it
    const packages = tool.npm.map((name) => {
      if (name !== "vite-ssr-i18n-basic") return name;
      const pack = ["pack", "--json", `${name}@latest`];
      return `./${JSON.parse(execFileSync("npm", pack, { cwd: dir, encoding: "utf8" }))[0].filename}`;
    });
    const flags = ["--no-audit", "--no-fund", `--before=${before}`];
    execFileSync("npm", ["install", ...flags, ...packages], { cwd: dir, ...quiet });
  }
};

const posts = () => {
  const dir = join(root, "posts");
  if (!existsSync(dir)) {
    const git = (...args) => execFileSync("git", ["-C", dir, ...args], quiet);
    mkdirSync(dir);
    git("init", "-q");
    git("fetch", "-q", "--depth=1", POSTS.from, POSTS.commit);
    git("checkout", "-q", "FETCH_HEAD");
  }
  const files = globSync(`_markdown-samples/${POSTS.count}/*.md`, { cwd: dir }).sort();
  return files.map((file) => {
    const [, title, text] = /^---\ntitle: (.*)\n---\n([^]*)$/.exec(
      readFileSync(join(dir, file), "utf8"),
    );
    return { name: `page-${basename(file, ".md")}`, locale: "en", title, text };
  });
};

// The name of each begins with "page-"
const SITES = [
  {
    name: "with lists, tables and code, in two languages",
    pages: () =>
      Array.from({ length: files }, (_, i) =>
        ["en", "fr"].map((locale) => ({ name: `page-${i}`, locale, ...sample(i, locale) })),
      ).flat(),
  },
  {
    name: "of plain text, from Zach Leatherman's benchmark",
    pages: posts,
    without: ["Astro", "VitePress", "Zensical"],
  },
];

const fill = (name, pages) => {
  const tool = tools[name];
  const dir = join(root, name);
  // Pages of the site before
  for (const old of globSync("**/page-*.md", { cwd: dir, exclude: (f) => f === "node_modules" })) {
    rmSync(join(dir, old));
  }
  const french = pages.some(({ locale }) => locale === "fr");
  for (const [file, content] of Object.entries(tool.files)) {
    const link = french ? "" : / <a href="[^"]*">Français<\/a>/;
    write(join(dir, file), content.replace(link, ""));
  }
  const text = tool.markdown ?? yaml;
  for (const page of pages) {
    write(join(dir, tool.pages(page.name, page.locale)), text(page, page.locale));
  }
};

const measure = (name, pages, env) => {
  const tool = tools[name];
  const dir = join(root, name);
  const best = { first: Infinity, again: Infinity, edit: Infinity };
  let spent = 0;
  const build = (kind) => {
    const [command, ...args] = tool.run(env);
    const start = performance.now();
    const { status, stdout, stderr } = spawnSync(command, args, {
      cwd: dir,
      env: { ...process.env, ASTRO_TELEMETRY_DISABLED: "1", ...env },
      maxBuffer: 1 << 28,
      timeout: 5 * 60 * 1000,
    });
    const seconds = (performance.now() - start) / 1000;
    if (status !== 0) throw new Error(`${String(stdout).slice(-2000)}${stderr}`);
    best[kind] = Math.min(best[kind], seconds);
    spent += seconds;
  };
  for (let run = 0; run < RUNS.least || (run < RUNS.most && spent < RUNS.seconds); run++) {
    for (const path of tool.clean) rmSync(join(dir, path), { recursive: true, force: true });
    build("first");
    build("again");
    appendFileSync(join(dir, tool.pages(pages[0].name, "en")), `\nEdited, run ${run}.\n`);
    build("edit");
  }
  const made = globSync("**/page-*{.html,/index.html}", { cwd: join(dir, tool.out) });
  if (made.length !== pages.length) throw new Error(`made ${made.length} pages`);
  // Some tools go on after a mistake, with a page that lacks something
  const edited = made.find((file) => file.includes(pages[0].name) && !file.startsWith("fr"));
  if (!readFileSync(join(dir, tool.out, edited), "utf8").includes("Edited, run 2.")) {
    throw new Error("did not make the edited page again");
  }
  return best;
};

const results = {
  date: new Date().toISOString(),
  cores: cpus().length,
  cpu: cpus()[0].model,
  node: process.version,
  sites: [],
};
console.log(`${results.cores} × ${results.cpu}, Node ${results.node}. In milliseconds.`);
const installed = {};
for (const { name, pages: make, without = [] } of SITES) {
  const pages = make();
  const site = { name, pages: pages.length, tools: [] };
  results.sites.push(site);
  console.log(`\n${pages.length} pages ${name}\n`);
  console.log("| | First | Again | Edit |\n|---|--:|--:|--:|");

  // A new version may need other settings: the other tools are still compared
  const attempt = (label, name, env = {}) => {
    const row = { name: label, version: "", ours: name === "Plumelet" };
    try {
      if (!installed[name]) {
        install(name);
        installed[name] = versionOf(name);
      }
      row.version = installed[name];
      fill(name, pages);
      Object.assign(row, measure(name, pages, env));
    } catch (err) {
      console.error(`${label} failed: ${err.message}`);
      if (row.ours) process.exitCode = 1;
    }
    const cells = ["first", "again", "edit"].map(
      (kind) => (row[kind] * 1000 || undefined)?.toFixed(1) ?? "failed",
    );
    console.log(`| ${label} ${row.version} | ${cells.join(" | ")} |`);
    site.tools.push(row);
  };
  for (const name of names.filter((name) => !without.includes(name))) {
    attempt(name, name);
    if (name === "vite-ssr-i18n-basic") {
      attempt(`${name}, its fastest`, name, { OURS: "1", INCREMENTAL: "1" });
    }
  }
}
writeFileSync(join(root, "results.json"), JSON.stringify(results));
