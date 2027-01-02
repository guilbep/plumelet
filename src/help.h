// help.h: what `plumelet --help` and `plumelet help` tell. Lines of 80 characters at
// most. test.mjs looks whether all settings are here, and in the README.
#pragma once

#define HOME "https://github.com/guilbep/plumelet"

static const char USAGE[] =
  "plumelet " VERSION ": makes a website from Markdown and templates\n\n"
  "  plumelet new my-site           a small site to start from\n"
  "  plumelet new --docs my-site    documentation, with a menu and a search\n"
  "  plumelet dev [folder]          shows the site, and each change as you save it\n"
  "  plumelet [folder]              makes the site, in dist/: this is what you put\n"
  "                                 online\n"
  "  plumelet preview [folder]      shows dist/ as it will be online\n\n"
  "Without a folder, the site is where you are.\n\n"
  "  --port <n>     for dev and preview: another port\n"
  "  --all          makes all pages again, not only what changed\n"
  "  --version      the version\n\n"
  "More help:\n\n"
  "  plumelet help site             what goes where in a site\n"
  "  plumelet help templates        all that can be between {{ and }}\n"
  "  plumelet help settings         site.json\n"
  "  plumelet help markdown         what pages can have, and their first lines\n\n"
  HOME "\n";

static const char HELP_SITE[] =
  "A site is a folder:\n\n"
  "  src/pages/about.md          a page: /about, or /en/about with languages\n"
  "  src/pages/about.fr.md       the same page in French. Without one, all\n"
  "                              languages show about.md\n"
  "  src/pages/index.html        a page that is a template\n"
  "  src/layouts/main.html       what is around pages\n"
  "  src/partials/header.html    a part, for {{ include header }}\n"
  "  src/data/en.json            texts of templates, by language: {{ t nav.home }}\n"
  "  src/assets/                 css, scripts and images: made small, and with a\n"
  "                              hash in their name\n"
  "  public/                     goes online as it is: favicon.svg, robots.txt\n"
  "  routes.config.json          languages, addresses, and the menu\n"
  "  site.json                   settings: plumelet help settings\n\n"
  "  dist/                       the finished site, made by `plumelet`\n"
  "  .plumelet/                  what it remembers. Both can be deleted, and do not\n"
  "                              belong in git\n\n"
  "routes.config.json:\n\n"
  "  {\n"
  "    \"basePath\": { \"en\": \"/en\", \"fr\": \"/fr\" },\n"
  "    \"routes\": [\n"
  "      { \"key\": \"about\", \"path\": { \"en\": \"/about\", \"fr\": \"/a-propos\" },\n"
  "        \"title\": { \"en\": \"About\", \"fr\": \"À propos\" } },\n"
  "      { \"section\": \"Guide\", \"pages\": [{ \"key\": \"start\", \"title\": \"Start\" }] }\n"
  "    ]\n"
  "  }\n\n"
  "A page that is not in there is at the address of its file, and not in the menu.\n";

static const char HELP_TEMPLATES[] =
  "Between {{ and }} in layouts, partials and .html pages:\n\n"
  "  title  locale  direction       of this page\n"
  "  raw body                       the page itself, in a layout\n"
  "  raw toc                        links to its headings\n"
  "  page.key  page.path            which page it is, and its address\n"
  "  page.date  page.hero.title     the first lines of a page: help markdown\n"
  "  t nav.home                     a text of src/data, in this language\n"
  "  t hello name='Ann'             the same, with {{name}} in it filled in\n"
  "  url about                      the address of a page\n"
  "  here fr                        this page in another language\n"
  "  full here fr                   the same, with https://\n"
  "  asset /assets/css/site.css     the address of a file, with its hash\n"
  "  raw inline /assets/a.svg       what is in that file\n"
  "  srcset /assets/images/a.webp   its smaller sizes\n"
  "  upper locale                   in capitals\n"
  "  nav.next.path  nav.section     where this page is in the menu. Also nav.tab,\n"
  "                                 nav.group, and title of next and previous\n\n"
  "  if page.date                   when there is one. Also a == b, a != b\n"
  "  else  end\n"
  "  each l in languages            {{ l }}\n"
  "  each p in pages blog           pages in a folder, the newest first:\n"
  "                                 {{ p.title }} {{ p.path }}, and its first lines\n"
  "  each m in menu                 also m.section and m.group\n"
  "  each s in tabs                 the sections of the menu\n\n"
  "  layout main                    at the top of a page that is a template\n"
  "  title = t about.title          its title\n"
  "  include header                 src/partials/header.html\n\n"
  "Values are escaped: with `raw`, HTML stays HTML.\n"
  "From Eta? " HOME "#coming-from-eta\n";

static const char HELP_SETTINGS[] =
  "site.json, all of it optional:\n\n"
  "  \"siteUrl\": \"https://example.com\"   for sitemaps, and {{ full ... }}\n"
  "  \"defaultLocale\": \"en\"              the language at /, and of missing texts\n"
  "  \"layout\": \"main\"                   of Markdown pages that name none\n\n"
  "Off, unless you turn it on:\n\n"
  "  \"folders\": true                    /about/ in place of /about\n"
  "  \"search\": true                     dist/search-en.json, for a search\n"
  "  \"highlight\": true                  classes in code, for colours\n"
  "  \"diagrams\": true                   draws ```mermaid flowcharts\n"
  "  \"imageWidth\": 720                  the widest that your layout shows images\n"
  "  \"imageDimensions\": true            width and height on images, so that text\n"
  "                                     does not jump. The css needs height: auto\n"
  "  \"redirects\": { \"/old\": \"/new\" }    pages that lead to another\n"
  "  \"allInMenu\": true                  tells which pages routes.config.json lacks\n"
  "  \"checks\": \"error\"                  a missing link or text stops the build\n\n"
  "On, unless you turn it off with false:\n\n"
  "  \"images\"                           smaller images, and WebP\n"
  "  \"rewriteLinks\"                     links to .md files and to images get the\n"
  "                                     address that these have online\n"
  "  \"sitemaps\", \"notFound\", \"redirect\", \"webManifest\"\n"
  "                                     sitemap.xml, 404.html, / to the language of\n"
  "                                     the reader, site.webmanifest\n";

static const char HELP_MARKDOWN[] =
  "Pages are GitHub's Markdown: tables, lists to tick off, ~~strikethrough~~. Also:\n\n"
  "  [Install](../install.md#linux)       to another page, by its file\n"
  "  ![A cat](cat.jpg)                    a file next to the page\n"
  "  !!! note \"Title\"                     a box, with its text indented by 4. Also\n"
  "                                       warning, tip, danger and others; ??? can\n"
  "                                       be opened\n"
  "  > [!NOTE]                            the same, as GitHub writes it\n"
  "  ```mermaid                           a drawing, with \"diagrams\": true\n\n"
  "A page can start with names and values, between two lines of ---:\n\n"
  "  ---\n"
  "  title: About us                      else it is the first # heading\n"
  "  draft: true                          only in `plumelet dev`\n"
  "  layout: wide                         src/layouts/wide.html\n"
  "  date: 2027-01-31                     orders {{ each p in pages blog }}\n"
  "  tags: [a, b]                         {{ page.tags }} is `a, b`\n"
  "  hero:\n"
  "    image: cat.jpg                     {{ page.hero.image }}\n"
  "  links:\n"
  "    - url: /a                          {{ page.links.0.url }}\n"
  "  ---\n";

static int help(const char *about) {
  static const struct { const char *name, *text; } TOPICS[] = {
    {"site", HELP_SITE}, {"templates", HELP_TEMPLATES}, {"settings", HELP_SETTINGS}, {"markdown", HELP_MARKDOWN},
  };
  if (!about) return fputs(USAGE, stdout), 0;
  for (size_t i = 0; i < sizeof(TOPICS) / sizeof(*TOPICS); i++) if (!strcmp(about, TOPICS[i].name)) return fputs(TOPICS[i].text, stdout), 0;
  return fprintf(stderr, "there is no help for \"%s\", only for site, templates, settings and markdown\n", about), 2;
}
