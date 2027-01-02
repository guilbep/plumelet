# Plumelet

Makes a website from Markdown and templates, in several languages. It is one program of 2.5 MB, in C with some assembly: no Node, no packages. It makes the same site as [vite-ssr-i18n-basic](https://github.com/guilbep/vite-ssr-i18n-basic), 14 to 26 times faster.

## Install

On Linux, or a Mac with an Apple chip:

```sh
curl -fsSL https://raw.githubusercontent.com/guilbep/plumelet/main/install.sh | sh
```

[That script](install.sh) downloads the latest release, compares its checksum, and puts one file in `~/.local/bin`, without sudo. Run it again to update. To remove Plumelet, delete that file.

Or with Homebrew, which then also updates it:

```sh
brew tap guilbep/plumelet https://github.com/guilbep/plumelet
brew install guilbep/plumelet/plumelet
```

| Other ways | |
| - | - |
| By hand | the [releases](https://github.com/guilbep/plumelet/releases/latest) have `linux-x64`, `linux-arm64` and `macos-arm64`, and `SHA256SUMS` |
| On CI | a version that stays the same: `curl -fsSL https://raw.githubusercontent.com/guilbep/plumelet/main/install.sh \| PLUMELET_VERSION=0.1.8 PLUMELET_DIR=/usr/local/bin sh` |
| From here | `./build.sh` makes `build/plumelet`, with a C compiler |
| Windows | in [WSL](https://learn.microsoft.com/windows/wsl/install), as on Linux |

Then:

```sh
plumelet new my-site                # a small site to start from
plumelet dev my-site                # shows it, and each change to it
plumelet my-site                    # makes the site, in my-site/dist
plumelet preview my-site            # shows my-site/dist as it will be online
```

`plumelet --help` has the rest: `plumelet help templates`, `settings`, `markdown` and `site` tell what you can write, without leaving the terminal.

In `dev`, the browser hears of a change 2,000 to 4,500 µs after it is saved (on Linux), and a stylesheet shows without loading the page again: what you typed, opened or scrolled to stays. A page that a change does not touch stays as it is. Mistakes show in the page.

## Speed

[![Build times of Plumelet, Blades, Zola, vite-ssr-i18n-basic, Hugo, Eleventy, Astro, VitePress and Zensical](https://github.com/guilbep/plumelet/raw/benchmarks/results.svg)](https://github.com/guilbep/plumelet/tree/benchmarks)

Measured [every week](.github/workflows/benchmark.yml) with the latest version of each tool, the best of 3 to 15 runs of the whole process. The layout is plain, without syntax highlighting. The first site has a bit of everything, half in English and half in French. The second has the posts of [a benchmark by the maker of Eleventy](https://github.com/zachleat/bench-framework-markdown). It is not the same job for each:

- VitePress also makes a client-side app, and Zensical a full documentation theme, with a search index and a menu of all pages on each page.
- Plumelet and vite-ssr-i18n-basic also minify the HTML and look for links that lead nowhere.
- Blades and Zola, like most, make all pages each time. Only Plumelet and "its fastest" make just those that changed.
- "Its fastest" is vite-ssr-i18n-basic with its own build command and `incremental`.

On your machine: `./build.sh && node bench/compare.mjs <folder>`.

### A real wiki, next to Zensical

The same documentation site of 76 pages with both, in January 2027: Zensical 0.1.8 with its own theme, and Plumelet with a layout that looks the same. Both have a menu, a search, a table of contents, code colours and a dark mode.

| Lighthouse 13.9.1, phone | Zensical | Plumelet |
| - | - | - |
| Performance: home | 89 | **100** |
| Performance: text | 93 | **100** |
| Performance: large images | 73 | **100** |
| Performance: a diagram | 64 | **100** |
| Accessibility | 96 | **100** |
| Best practices | 96 | **100** |
| SEO | 100, and 92 with the images | the same |
| The main content shows after | 3.1 to 3.6 s, and 24.6 s with the images | **0.8 s** |
| To load: text / images / diagram | 290 / 4,694 / 2,015 KB | **104 / 491 / 157 KB** |

On a desktop, performance is 100, 100, 79 and 90 with Zensical, and 100 on all four with Plumelet. The middle of 3 runs, both behind the same server with gzip. What makes the difference: smaller images in WebP, diagrams drawn when the site is built, the site's own fonts, and little JavaScript.

| Build, ms | Zensical | Plumelet 0.1.8 | |
| - | - | - | - |
| All pages | 1,012 | **7.1** | 143x |
| One page edited | 479 | **3.7** | 129x |
| Nothing changed | 418 | **3.3** | 127x |
| The very first, with 27 images to make smaller, in up to 4 sizes | **1,012** | 2,132 | 0.47x |
| The very first, with `"images": false` | 1,012 | **25** | 40x |
| `plumelet dev`, until the first page is there | | **53** | |

The whole process, the middle of 3 to 31 runs, on 4 cores. Zensical leaves images as they are. Plumelet makes them smaller once, and keeps them in `.plumelet`; `plumelet dev` does not wait for that.

### Very large sites

To find what is slow, we also build sites that nobody has. Small pages, 100 in each folder, on 4 cores:

| | 2,000 pages | 20,000 | 200,000 | 2,000,000 |
| - | - | - | - | - |
| Nothing changed | 3.4 ms | 20 ms | 229 ms | 2.9 s |
| One page edited | 3.6 ms | 22 ms | 263 ms | 3.6 s |
| First build | 18 ms | 125 ms | 1.7 s | |

Even then it looks at every file, to see whether it changed: that is most of the time. The first build is with the Markdown already in the computer's memory; the first time after a restart, the disk sets the pace. With 2,000,000 pages the files no longer fit in this machine's memory of 16 GB, and making all of them again takes minutes.

### Cores

It uses all the cores that it may, up to 64, but the disk sets the pace: with one core, some nine tenths of the time of a first build are the system's, to read and write the files. The system also makes one file at a time in a folder. So more cores help less and less, and least of all with all pages in one folder:

| First build of 8,000 pages, ms | 1 core | 2 | 4 |
| - | - | - | - |
| In 100 folders | 109 | 68 | 40 |
| In one folder | 133 | 90 | 95 |

Starting any program takes 1.6 ms of that, and the disk most of the rest: a program that only creates 2,000 files of this size needs 7.6 ms. So with all four cores the assembly hardly shows in the whole; it does in the processor's time below. `node test/bench.mjs` measures Plumelet with its assembly and without, the plugin, and the Markdown converters alone:

| One core, 2,002 files | ms | MB/s |
| - | - | - |
| md4c, then minifying | 85 | 69 |
| The fast converter in C | 19 | 309 |
| With AVX2 | 6.8 | 864 |
| With AVX-512 | 5.5 | 1,074 |

These pages are all alike, which flatters every tool. On the 69 posts of a real blog, md4c takes 2.2 ms, the C 1.2 ms and the assembly 0.65 ms.

What the fast converter is not sure of, such as a list with empty lines in it, goes to md4c: those lines alone, not the whole page. On a documentation site of 76 pages it takes 2.2 ms, and md4c 5.1.

On GitHub's machines (first build / one page edited, in ms):

| | Plugin 4.2.0 | This | Converter in C | With assembly |
| - | - | - | - | - |
| Linux, ARM | 356 / 212 | 15.7 / 4.1 | 11.2 | 6.3 |
| Linux, AMD EPYC | 525 / 275 | 30.8 / 6.3 | 13.9 | 5.3 |
| macOS, M1 (virtual) | 522 / 225 | 93.4 / 7.4 | 13.0 | 7.1 |

What made the difference, in order:

1. **Not emptying files before writing them.** ext4 waits for the disk then: making all pages again went from 93 to 22 ms.
2. **Working layouts out once** for each language, minified and with their links rewritten, instead of for each page: 22 to 11 ms.
3. **Assembly for finding what matters in the text,** 64 bytes at a time: the program's own time went from 24 to 10 ms of processor.
4. Less work at the start, and a static program: 1.5 ms of the 5 that a small edit takes.

Flags (`-march=native`, link-time) changed little. Clang 18 instead of gcc 13 makes a documentation site of 76 pages in 12 ms instead of 15, and the 2,000 pages as fast: `build.sh` takes it where it is. One thread per folder when making files, which looked sure to help, did not.

## Images

What is in `src/assets/images` gets its hash in its name. PNG and JPEG also get smaller, and a WebP version: `{{ asset /assets/images/photo.webp }}`. In Markdown it is `![Photo](/assets/images/photo.webp)`, with the image's folder when there is one. That takes 0.1 to 3 s for each photo, so it is done once: `.plumelet/cache` keeps the results, which you can [keep on CI too](#on-ci). Of an image next to a page only the WebP is made, as nothing can ask for the other: that takes half the time.

`plumelet dev` does not wait for it: what is not in the cache yet is shown as it is, and the next `plumelet` makes it smaller. So run that before you put `dist/` online. `"images": false` in `site.json` leaves all images as they are; a `photo.webp` that there is not is then the `photo.jpg` itself.

### In several sizes

A phone does not need a photo of 1,600 pixels. So each WebP also comes 480, 800 and 1,200 pixels wide, when the image is wider than that, and the file gets smaller. Images in Markdown get them by themselves:

```html
<img src="/assets/images/photo.1f2e3d4c.webp" srcset="/assets/images/photo-480.1f2e3d4c.webp 480w, …" sizes="(min-width: 672px) 672px, 100vw" alt="Photo">
```

The browser takes the smallest one that is sharp on its screen. On [the wiki](#a-real-wiki-next-to-zensical), all images together are 1,418 KB for a large screen, 795 KB for an iPhone, and 415 KB for the phone that Lighthouse plays. No image is shown larger or smaller than before.

| In `site.json` | |
| - | - |
| `"imageWidth": 672` | how wide your layout shows an image at most, in pixels. Without it, a large screen takes the full image |
| `"imageDimensions": true` | adds `width` and `height`, so that the text does not jump when an image arrives. Your CSS then needs `img { max-width: 100%; height: auto; }`, or images look stretched. The starters have both |

In a template it is up to you, as only you know how wide the image is there:

```html
<img src="{{ asset /assets/images/hero.webp }}" srcset="{{ srcset /assets/images/hero.webp }}" sizes="100vw" alt="">
```

An `<img>` that has its own `srcset` or `sizes` stays as it is. Images of `plumelet dev` that wait, and a `photo.webp` made by hand, have one size.

### On CI

Each run of CI starts from nothing, and makes all images again. Keep `.plumelet/cache`, and only new ones take time: the first build of [the wiki](#a-real-wiki-next-to-zensical), with 27 images, takes 35 ms in place of 4,600. Images are in there by their content, so an old cache, or one with missing files, never gives other pages. What no page used for a month goes.

GitHub Actions:

```yaml
- uses: actions/checkout@v4
- uses: actions/cache@v4
  with:
    path: .plumelet/cache
    key: images-${{ hashFiles('src/**/*.png', 'src/**/*.jpg', 'src/**/*.jpeg') }}
    restore-keys: images-
- run: curl -fsSL https://raw.githubusercontent.com/guilbep/plumelet/main/install.sh | PLUMELET_VERSION=0.1.8 PLUMELET_DIR=/usr/local/bin sh
- run: plumelet
```

GitLab:

```yaml
build:
  image: debian:stable-slim
  cache:
    key: images
    paths: [.plumelet/cache]
  script:
    - apt-get update && apt-get install -y --no-install-recommends curl ca-certificates
    - curl -fsSL https://raw.githubusercontent.com/guilbep/plumelet/main/install.sh | PLUMELET_VERSION=0.1.8 PLUMELET_DIR=/usr/local/bin sh
    - plumelet
  artifacts:
    paths: [dist]
```

### Next to sharp

On 29 test photos, next to sharp as the plugin uses it:

| | Plumelet | sharp |
| - | - | - |
| JPEG | 397 KB | 404 KB |
| PNG | 1,816 KB | 1,746 KB |
| WebP | 655 KB | 657 KB |

Each pixel of a PNG looks for the nearest of up to 256 colours: that search is in assembly (`nearest-*.S`), 5 to 8 times faster than C on Intel, and 1.4 times on ARM. Each machine makes the same files, to the byte.

The quality is the same for JPEG and WebP. PNG keeps a little more of it. Photos are turned upright, and lose their place, camera and preview. Colour profiles other than sRGB stay. An animated PNG, or a JPEG for print, is copied as it is.

## Templates

Pages are `.md`, or `.html` templates in `src/pages`; layouts are in `src/layouts`, partials in `src/partials`. `routes.config.json` and `src/data` are the plugin's.

```html
{{ layout main }}
{{ title = t home.title }}
<h1>{{ t home.title }}</h1>
{{ each l in languages }}<a href="{{ here l }}"{{ if l == locale }} aria-current="true"{{ end }}>{{ upper l }}</a>{{ end }}
{{ each post in pages blog }}<a href="{{ post.path }}">{{ post.title }}</a> {{ post.date }}{{ end }}
```

All of the language is at the top of [template.h](src/template.h), and [starter/](starter) is a small site in it. `site.json` has the settings:

| | |
| - | - |
| `siteUrl`, `defaultLocale` | as the plugin's |
| `layout` | of Markdown pages that name none; `"main"` |
| `images`, `rewriteLinks`, `sitemaps`, `notFound`, `redirect`, `webManifest` | `false` turns it off |
| `imageWidth`, `imageDimensions` | [how images in Markdown are shown](#in-several-sizes) |
| `search` | `true` makes `dist/search-en.json`, for a search in the browser |
| `highlight` | `true` puts `<span class="k">` around keywords and keys in code, `s` strings, `c` comments, `n` numbers. The colours are yours. In HTML, Vue, Svelte and Astro, scripts and styles are coloured as what they are |
| `diagrams` | `true` draws the flowcharts of Mermaid (<code>```mermaid</code>) as SVG, without a script in the browser. Subgraphs go in the direction of the whole. Other diagrams [stay code](src/diagram.h) |
| `folders` | `true` makes `/about/` and `about/index.html`, which a server without settings finds, instead of `/about` |
| `redirects` | `{ "/old/": "/new/" }` makes a page at the old address that leads to the new one |
| `feeds` | `["blog"]` makes [an RSS feed](#a-blog) of the pages in `src/pages/blog` |
| `checks` | `"error"`: the program fails when a link, a heading that one leads to (`page.md#install`), or a translation is missing |
| `allInMenu` | `true` reports pages that `routes.config.json` does not have, and so no menu. `{ "key": "old/page", "hidden": true }` there is for one that is left out on purpose |

### First lines of a page

Names and values at the top of a Markdown page are for its layout, and for lists of pages:

```yaml
---
title: About us
hero:
  title: Hello
  image: cat.jpg
links:
  - text: Docs
    url: /docs
tags: [a, b]
---
```

| | |
| - | - |
| `{{ page.hero.title }}` | a value in another |
| `{{ if page.hero }} … {{ end }}` | when there is one |
| `{{ page.links.0.url }}` | of the first link: lists start at 0 |
| `{{ page.tags }}` | `a, b` |
| `{{ each post in pages blog }}{{ post.hero.title }}{{ end }}` | of other pages |

It is the part of YAML that pages use: values in others, lists, quotes, and texts of several lines with `|` and `>`. All values are texts. What Plumelet does not know, as `&` and `*`, is an error that names the line; it does not guess.

### A blog

Posts are pages in a folder, and `{{ each post in pages blog }}` lists them, the newest first. Two things more:

**A page for each tag.** Posts have `tags: [CSS, Node.js]`, and one template makes the pages, `src/pages/tags/[tag].html`:

```html
{{ layout main }}
<h1>{{ tag }}</h1>
{{ each post in tagged tag }}<a href="{{ post.path }}">{{ post.title }}</a>{{ end }}
```

| | |
| - | - |
| `{{ raw tags }}` | in a layout: links to the tags of the page |
| `{{ each t in tags }}{{ t.title }} {{ t.path }} {{ t.count }}{{ end }}` | all tags, for a page `src/pages/tags.html` |
| `{{ each t in post.tags }}{{ t.title }}{{ end }}` | of a post in a list |

`Node.js` is at `/en/tags/node-js`, and `C++` at `/en/tags/cplusplus`. Two that get the same address, as `CSS` and `css`, are reported. A page that you write yourself, as `src/pages/tags/css.md`, comes before the template.

**A feed.** `"feeds": ["blog"]` in `site.json` makes `/en/blog/feed.xml`, one for each language, with the newest 50 posts: title, address, `date`, `description` and tags. It needs `siteUrl`. Its title is `site.name` of `src/data`, or `meta.title`. In the layout, for programs that look for it:

```html
<link rel="alternate" type="application/rss+xml" href="{{ feed blog }}">
```

### Coming from Eta

Plumelet does not run Eta, or any JavaScript, while it makes the site. There are small engines for it, as QuickJS, but the cost is speed: Plumelet reads a layout once, works out all but what depends on the page, and then makes each page with a few copies. With code in the layout, which might do anything, it would have to run it again for each page.

So templates have to be written again, once. Most of it is one for one:

| Eta | Plumelet |
| - | - |
| `<% layout('/layouts/main') %>` | `{{ layout main }}` |
| `<%~ include('/partials/head') %>` | `{{ include head }}` |
| `<%= t('home.title') %>` | `{{ t home.title }}` |
| `<%~ t('about.text', { who: '<b>Ann</b>' }) %>` | `{{ raw t about.text who='<b>Ann</b>' }}` |
| `<%= title %>` and `<%~ body %>` | `{{ title }}` and `{{ raw body }}` |
| `<% if (locale === 'fr') { %> … <% } else { %> … <% } %>` | `{{ if locale == 'fr' }} … {{ else }} … {{ end }}` |
| `<% for (const post of pagesIn('blog')) { %> … <% } %>` | `{{ each post in pages blog }} … {{ end }}` |
| `<%= frontmatter.color %>`, and `post.frontmatter.color` in a list | `{{ page.color }}`, and `{{ post.color }}` |

You need not know the table by heart. Rename one `.eta` file to `.html`, and build. The error, which `plumelet dev` also shows in the page, goes through the file:

```
error: src/layouts/main.html is for Eta, which Plumelet does not run. Write this instead:
  line 1: <% layout('/layouts/base') %>  ->  {{ layout base }}
  line 4: <%= loc.toUpperCase() %>  ->  {{ upper loc }}
  line 9: <%= Math.round(words / 200) %>  ->  ?
```

A `?` is for code that depends on what you want. What to do then:

- **A value that code worked out**, as `title.toUpperCase()` or the minutes it takes to read a page: write it in the frontmatter or in `src/data`. What is only looks, as capitals, is for CSS: `text-transform: uppercase`.
- **A filter**, as posts of one kind: give those pages a tag, or put them in a folder, and use `tagged <tag>` or `pages <folder>`. Drafts need none.
- **Data from a file or another site**: a small script, in any language, writes a partial before the build. `plumelet dev` shows the change as soon as the script ran again.

  ```js
  // team.mjs: node team.mjs && plumelet
  import { readFileSync, writeFileSync } from "node:fs";

  const team = JSON.parse(readFileSync("team.json", "utf8"));
  const escape = (text) => text.replace(/&/g, "&amp;").replace(/</g, "&lt;");
  writeFileSync(
    "src/partials/team.html",
    team.map((name) => `<li>${escape(name)}</li>`).join("\n"),
  );
  ```

  ```html
  <ul>{{ include team }}</ul>
  ```

- **Something that happens in the browser** is as before: a script in `src/assets/js`, or a `<script>` in a template.

If your templates are mostly code, [vite-ssr-i18n-basic](https://github.com/guilbep/vite-ssr-i18n-basic) is the better choice. It runs Eta, and uses the same `routes.config.json`, `src/data` and Markdown.

### Coming from Zensical or Material for MkDocs

The Markdown mostly stays as it is: notes with `!!!` and `???`, tables, lists to tick off, Mermaid flowcharts, links to `.md` files, and images next to pages.

1. `plumelet new --docs my-docs` makes the site, with a menu, a search and a dark mode.
2. Copy what is in `docs/` to `my-docs/src/pages`.
3. The menu comes from the folders. For another order, write `nav` into `routes.config.json`: a page is `{ "key": "guide/install", "title": "Install" }`, its file without `.md`, and a section is `{ "section": "Guide", "pages": [ … ] }`. Two levels deep.
4. In `site.json`, `"folders": true` keeps addresses as `/guide/install/`. `"diagrams": true` and `"highlight": true` are the same as there.
5. `plumelet my-docs` names links, headings and images that lead nowhere. A link in a layout is named once, with the layout. Links to a heading with a sign in it change: "AI & tools" is `#ai--tools`, as on GitHub, and not `#ai-tools`.

| Zensical | Plumelet |
| - | - |
| `site_name`, `site_url` | the layout, and `siteUrl` in `site.json` |
| `theme`, `extra_css` | `src/layouts/main.html` and `src/assets/css`: they are yours to change |
| `plugins: search` | `"search": true` |
| `repo_url`, `edit_uri` | a link in the layout: `https://…/src/pages/{{ page.key }}.md` |
| plugins, macros, `mkdocstrings` | nothing: a script can write the `.md` files before |
| diagrams other than flowcharts | stay code |

## Documentation

`plumelet new --docs <folder>` starts a documentation site with a menu, a search, a table of contents and a dark mode. What it is made of works in any layout:

`routes.config.json` can have sections, two levels deep. In one, a page only needs its `key` and `title`:

```json
{ "section": "Deploy", "pages": [
  { "key": "Docker basics", "title": "Docker" },
  { "section": "Servers", "pages": [{ "key": "traefik", "title": "Traefik" }] } ] }
```

Or it takes the pages of a folder, and a new file is in the menu without another change:

```json
{ "section": "Guide", "folder": "guide" }
```

- A title is that of the page. The order is `order: 1` in the frontmatter, then the name.
- A folder in it is an inner section. Its name, and that of a section without `section`, is the title of `guide.md` or `guide/index.md`, or else the folder's.
- `{ "folder": "." }` is the whole site: each folder is a section.
- It mixes with what you write: pages in `pages` come first, and what is listed anywhere by hand is not repeated. `{ "key": "guide/old", "hidden": true }` leaves one out.
- The title of an `.html` page is not known there, only its name: list it by hand.

| In a layout | |
| - | - |
| `{{ each tab in tabs }}` | each section, and each page outside one: `title`, `path` |
| `{{ each item in menu }}` | each page, now also with `section`, `group` (the inner section) and `starts` (the group, at its first page) |
| `nav.tab`, `nav.section`, `nav.group`, `nav.title` | where this page is |
| `nav.previous.path`, `nav.next.title`… | the pages around it; empty when there is none |
| `{{ raw toc }}` | links to the page's headings, as lists |

Markdown has notes: `!!! warning "Title"` and `??? question` (folded; `???+` is open) with their text indented by 4, and `> [!NOTE]`. They become `<div class="admonition warning">` and `<details>`; the styles are yours.

A Markdown page with `draft: true` in its frontmatter is not in a build: no page, and nothing in lists, menus, sitemaps or the search. `plumelet dev` shows it. A draft in a public repository can still be read there.

Images and documents can be next to the pages that show them: PNG, JPEG, WebP, AVIF, GIF, SVG, PDF, Office files, CSV, ZIP, sound and video. Only those go online that a page shows or links to; the build names the others once. Other kinds of files never do, and a link to one is reported.

The search index is a list of pages, each with `path`, `title`, `section`, `group`, and `parts`: `[id, heading, text]`.

## How we know that it makes the same

- Three sites, the starter, the 2,000 pages and a real one of 140, have HTML, sitemaps, manifests and stylesheets that are byte for byte the plugin's.
- `unit.c` has the parts on their own, `cases.mjs` pages and the HTML that each has to give (`test/cases/`), and the 652 examples of CommonMark's specification.
- `browser.mjs` uses the documentation site of `new --docs` in Chrome: search, menu, dark mode, copying, a phone's width; and changes files while `plumelet dev` shows them.
- `fuzz` makes random pages, and compares the fast converter with md4c, and the assembly with C. `compare.mjs` compares both with the plugin.
- `fuzz-site.mjs` builds sites with random mistakes in their templates, settings and pages.
- `highlight.mjs` takes the colours out of random code again, which has to leave the same text.
- `diagrams.mjs` draws random flowcharts: nothing may be missing, no two boxes on each other, and in a subgraph only what belongs there.
- `fields.mjs` reads random frontmatter, and compares it with the `yaml` package.
- `fuzz-dev.mjs` changes, moves, links and deletes files at random while `plumelet dev` runs, which then has to have what a new build makes.
- `minify-check.mjs` does that for HTML and CSS. `minify-js-check.mjs` has Oxc read scripts before and after.
- `images.mjs` compares images of 28 kinds with what sharp makes, and then tries broken ones.
- `build.sh check` makes each page both ways, with and without the layout that was worked out before, under AddressSanitizer.

## What it lacks

Not planned, and why:

- **Eta and JavaScript in templates**: a page would take as long as JavaScript does. [What to do instead](#coming-from-eta).
- **Shorter names in scripts**: they would be some 6% smaller, for a part that can break them. A script that the program is not sure about is left alone.
- **AVIF and GIF** made smaller: AVIF takes many times longer than WebP, and needs a large library. Both are copied as they are.
- **Extensions of `marked`**: they are JavaScript. Notes, tabs, diagrams and colours are built in.
- **Vite**: no plugins, TypeScript, or packages in scripts. Vite can make a script, which you then put in `src/assets`.
- **Windows**: only in WSL.

When somebody needs it: other diagrams than flowcharts, `localesMeta`, and a 404 page with its own Markdown in all languages. [Say so](https://github.com/guilbep/plumelet/issues).

## Files

| In `src/` | |
| - | - |
| `plumelet.c` | pages, templates at work, links, files |
| `plan.h` | layouts worked out before the pages |
| `template.h`, `pages.h`, `extras.h`, `checks.h`, `dev.h` | reading templates; built-in pages; sitemaps and the like; missing links; the server |
| `menu.h`, `briefs.h` | a menu from folders, and what is known of pages before they are made |
| `tags.h`, `feeds.h` | a page for each tag, and RSS |
| `anchors.h` | links to headings that are not there |
| `drafts.h` | pages that are not in a build yet |
| `fields.h` | the first lines of a page |
| `help.h` | what `--help` tells |
| `eta.h` | what to write instead of each Eta tag |
| `pictures.h`, `linked.h`, `images.c` | images: which to make, which of those next to pages to put online, and the JPEG and PNG encoders |
| `sizes.h` | `srcset` for images in Markdown |
| `docs.h`, `highlight.h`, `diagram.h` | notes, navigation, table of contents and search; colours for code; flowcharts, `groups.h` with subgraphs |
| `markdown.c` | the fast converter, and what the plugin does after md4c |
| `index-*.S`, `find-*.S`, `nearest-*.S`, `md5-*.S` | the assembly: AVX-512, AVX2, ARM |
| `html.h`, `base.h` | minifying; strings, files, JSON |

In `vendor/` is code of others, part of the program:

| | | |
| - | - | - |
| [md4c](https://github.com/mity/md4c) 0.5.3 | MIT | Markdown that the fast converter leaves alone. A few lines changed: look for "changed for this project". |
| [libwebp](https://chromium.googlesource.com/webm/libwebp) 1.6.0 | BSD | makes WebP: the encoder alone. Its trellis is another one: look for "Changed for this project". |
| [libdeflate](https://github.com/ebiggers/libdeflate) 1.27 | MIT | packs PNG |
| [stb_image](https://github.com/nothings/stb) 2.34 | public domain | reads PNG and JPEG |

## Releasing

Change `VERSION` in `src/plumelet.c` in a pull request. Once it is merged: *Actions > Release > Run workflow*, on `main`. It makes the programs on each kind of machine, tests them, and puts them in a release.

## Working on it

`npm ci` installs what the tests compare with. Then `./build.sh`, and `npm test`. With [tcc](https://bellard.org/tcc/), `./build.sh dev` compiles all of it in 30 ms, to try things.

After a change that is meant to change pages, `UPDATE=1 node test/cases.mjs` writes `test/cases/*.html` again: git then shows what is different. `npm run browser` needs Chrome.

`npm run all` is what a pull request gets: both builds, and all tests side by side, with three seconds for each random one. That takes about a minute. `npm run all 60 fuzz` gives a minute to those with `fuzz` in their name. [Every night](.github/workflows/nightly.yml) each gets two minutes, on Linux, ARM and macOS, and the images are compared in all kinds; what it finds becomes an issue.
