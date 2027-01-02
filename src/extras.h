// extras.h: what a site gets besides its pages: sitemaps, 404 pages, web
// manifests, the redirect to a visitor's language. Included by plumelet.c.
#include "pages.h"

static int wanted(const char *name, int otherwise) { // a yes or no in site.json
  Json *value = get(settings, str(name));
  return value ? !is(value, "false") : otherwise;
}

static void add_json_text(Buf *b, Str s) {
  add_char(b, '"');
  size_t done = 0;
  for (size_t i = 0; i < s.n; i++) {
    unsigned char c = s.p[i];
    if (c >= 32 && c != '"' && c != '\\') continue; // nearly all
    add(b, (Str){s.p + done, i - done}), done = i + 1;
    const char *at = c ? strchr("\"\"\\\\\nn\rr\tt\bb\ff", c) : NULL;
    if (at) add_char(b, '\\'), add_char(b, at[1]);
    else add(b, text("\\u%04x", c));
  }
  add(b, from(s, done));
  add_char(b, '"');
}
static void add_json(Buf *b, Json *json) {
  if (json->type == '"') {
    add_json_text(b, json->text);
  } else if (json->type == 'x') {
    add(b, json->text);
  } else {
    add_char(b, json->type);
    for (Json *c = json->child; c; c = c->next) {
      if (c != json->child) add_char(b, ',');
      if (json->type == '{') add_json_text(b, c->key), add_char(b, ':');
      add_json(b, c);
    }
    add_char(b, json->type == '{' ? '}' : ']');
  }
}

// Written only when it is not the same already
static void write_changed(const char *path, Str content) {
  Buf old = {0};
  if (!make_all && read_into(&old, path, 0) && same(as_str(old), content)) return free(old.p);
  free(old.p);
  write_file(path, content);
}

// What make_extras() made. They are made again when their own stamp is another
// one, or one of them is: it has a line for each, as STATE.
#define EXTRAS ".plumelet/extras"
static List extras;
static void write_extra(const char *path, Str content) {
  write_changed(path, content);
  find_linked(str(path), content);
  push(&extras, str(path));
}

static void make_sitemaps(Str today) {
  Buf index = {0};
  add(&index, S("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<sitemapindex xmlns=\"http://www.sitemaps.org/schemas/sitemap/0.9\">\n"));
  for (int l = 0; l < locale_count; l++) {
    Buf b = {0};
    reserve(&b, page_count * (400 + 160 * locale_count));
    add(&b, S("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<urlset xmlns=\"http://www.sitemaps.org/schemas/sitemap/0.9\" "
              "xmlns:xhtml=\"http://www.w3.org/1999/xhtml\">\n"));
    for (size_t i = 0; i < page_count; i++) {
      Page *page = &pages[i];
      if (!page->path[l].n) continue;
      add(&b, S("    <url>\n    <loc>")), add(&b, site_url), add_path(&b, page->path[l]);
      add(&b, S("</loc>\n    <lastmod>")), add(&b, today);
      add(&b, S("</lastmod>\n    <changefreq>weekly</changefreq>\n    <priority>"));
      add(&b, page->priority.n ? page->priority : S("0.8"));
      add(&b, S("</priority>\n    "));
      for (int a = 0; a < locale_count; a++) {
        if (!page->path[a].n) continue;
        add(&b, S("                    <xhtml:link rel=\"alternate\" hreflang=\"")), add(&b, locales[a]);
        add(&b, S("\" href=\"")), add(&b, site_url), add_path(&b, page->path[a]), add(&b, S("\" />\n"));
      }
      add(&b, S("                </url>\n"));
    }
    add(&b, S("</urlset>\n"));
    write_extra(text("dist/sitemap-%.*s.xml", ARG(locales[l])).p, as_str(b));
    add(&index, text("    <sitemap>\n    <loc>%.*s/sitemap-%.*s.xml</loc>\n    <lastmod>%.*s</lastmod>\n    </sitemap>\n", ARG(site_url),
                     ARG(locales[l]), ARG(today)));
  }
  add(&index, S("</sitemapindex>\n"));
  write_extra("dist/sitemap-index.xml", as_str(index));
}

// The folder of a language: the first part of its home page's path
static Str folder_of(int l) {
  Page *home = find_page(S("landing_page"));
  if (!home || !home->path[l].n) return locales[l];
  Str p = home->path[l];
  while (p.n && *p.p == '/') p = from(p, 1);
  size_t n = 0;
  while (n < p.n && p.p[n] != '/') n++;
  return n ? (Str){p.p, n} : locales[l];
}

static Str translation(int l, const char *key, const char *second, Str otherwise) {
  const char *keys[] = {key, second};
  for (int k = 0; k < 2; k++) {
    if (!keys[k]) continue;
    Json *found = get_path(data[l], str(keys[k]));
    if (!found) found = get_path(data[default_locale], str(keys[k]));
    if (is_text(found) && found->text.n) return found->text;
  }
  return otherwise;
}

#include "feeds.h"

// One of the pages in pages.h
static void make_own(const char *source, const char *output, Page *page, int l, Str title, Fields *fields) {
  Program program = {0};
  Build b = {.locale = l, .file = "a built-in page", .title = {.kind = F_TITLE}, .body = constant(S(""))};
  TemplateIn in = {str(source), "a built-in page", source};
  work_out(&b, &program, read_nodes(&in, 0, NULL), NULL);
  Buf html = {0};
  run(&program, &(Now){.page = page, .l = l, .title = title, .fields = fields}, &html);
  char *small = alloc(html.n + 1);
  write_extra(output, (Str){small, minify_html(as_str(html), small)});
}

// `"redirects": {"/old": "/new"}`: a page at the old address that leads to the new
// one, with its `?` and `#`. Any host can do that.
static Json *redirects(void) {
  Json *all = get(settings, S("redirects"));
  return all && all->type == '{' ? all->child : NULL;
}
static void check_redirects(void) {
  for (Json *r = redirects(); r; r = r->next) {
    if (!is_text(r) || !r->text.n || !starts(r->key, S("/")) || find_text(r->key.p, r->key.n, "..", 2) || memchr(r->key.p, 0, r->key.n)) {
      fail("site.json: a redirect is \"/old\": \"/new\", not \"%.*s\"", ARG(r->key));
    }
    if (page_at(decoded(r->key))) fail("site.json: there is a page at %.*s, which cannot be a redirect too", ARG(r->key));
  }
}
static Str path_in(Str url) { // without `?` and `#`
  size_t n = 0;
  while (n < url.n && url.p[n] != '?' && url.p[n] != '#') n++;
  return (Str){url.p, n};
}
static void make_redirects(void) {
  for (Json *r = redirects(); r; r = r->next) {
    Str old = decoded(r->key), path = path_in(r->text);
    Buf to = {0}, b = {0}, in_html = {0};
    if (*path.p == '/' && !starts(path, S("//"))) {
      Buf address = {0};
      for (Str p = decoded(path); p.n; p = from(p, 1)) {
        if (strchr(" \"<>%?#", *p.p)) add(&address, text("%%%02X", (unsigned char)*p.p));
        else add_char(&address, *p.p);
      }
      add(&to, as_str(address)), add(&to, from(r->text, path.n));
    } else {
      add(&to, r->text);
    }
    add_escaped(&in_html, as_str(to));
    add(&b, S("<!doctype html><meta charset=\"utf-8\"><title>Moved</title><meta name=\"robots\" content=\"noindex\"><noscript><meta http-equiv=\"refresh\" content=\"0; url="));
    add(&b, as_str(in_html)), add(&b, S("\"></noscript><a href=\"")), add(&b, as_str(in_html)), add(&b, S("\">")), add(&b, as_str(in_html));
    add(&b, S("</a><script>const a = document.querySelector(\"a\"); a.search ||= location.search; a.hash ||= location.hash; location.replace(a.href)</script>\n"));
    while (starts(old, S("/"))) old = from(old, 1);
    Str end = !old.n || ends(old, S("/")) ? S("index.html") : ends(old, S(".html")) ? S("") : makes_folders ? S("/index.html") : S(".html");
    write_extra(text("dist/%.*s%.*s", ARG(old), ARG(end)).p, as_str(b));
  }
}

static void make_all_extras(const char *today) {
  make_redirects();
  make_feeds();
  if (wanted("sitemaps", 1)) make_sitemaps(str(today));

  Buf list = {0};
  for (int l = 0; l < locale_count; l++) add_char(&list, l ? ',' : '['), add_json_text(&list, locales[l]);
  add_char(&list, ']');
  Page *listed = find_page(S("404")), missing = new_page(S("404"));
  if (listed) missing.priority = listed->priority, missing.hidden = listed->hidden;
  for (int l = 0; l < locale_count; l++) {
    if (listed) missing.file[l] = listed->file[l], missing.path[l] = listed->path[l], missing.title[l] = listed->title[l];
    if (!missing.path[l].n) missing.path[l] = text("/%.*s/404", ARG(locales[l]));
  }
  if (wanted("notFound", 1) && !missing.file[default_locale].n) {
    for (int l = 0; l < locale_count; l++) {
      Str nothing = S("The page you are looking for could not be found.");
      Field items[] = {{S("languages"), as_str(list)},
                       {S("heading"), translation(l, "404.heading", NULL, S("404 - Page Not Found"))},
                       {S("description"), translation(l, "404.description", NULL, nothing)},
                       {S("message"), translation(l, "404.message", NULL, nothing)}};
      make_own(NOT_FOUND_PAGE, text("dist/%.*s/404.html", ARG(folder_of(l))).p, &missing, l,
               translation(l, "404.title", NULL, S("404 - Page Not Found")), &(Fields){items, 4, 4});
    }
  }
  if (wanted("redirect", locale_count > 1)) {
    Buf routes = {0};
    for (int l = 0; l < locale_count; l++) {
      add_char(&routes, l ? ',' : '{'), add_json_text(&routes, locales[l]), add(&routes, S(":["));
      int some = 0;
      for (size_t i = 0; i < page_count; i++) {
        if (!pages[i].path[l].n) continue;
        if (some++) add_char(&routes, ',');
        add(&routes, S("{\"key\":")), add_json_text(&routes, pages[i].key);
        add(&routes, S(",\"path\":")), add_json_text(&routes, pages[i].path[l]), add_char(&routes, '}');
      }
      add_char(&routes, ']');
    }
    add_char(&routes, '}');
    Field items[] = {{S("languages"), as_str(list)}, {S("routes"), as_str(routes)}};
    make_own(REDIRECT_PAGE, "dist/index.html", &missing, default_locale, S("Language selection"), &(Fields){items, 2, 2});
  }
  if (wanted("webManifest", 1)) {
    Json *base = read_json("public/site.webmanifest"), *icons = get(base, S("icons"));
#define OWN(key, otherwise) (is_text(get(base, S(key))) ? get(base, S(key))->text : S(otherwise))
    for (int l = 0; l < locale_count; l++) {
      Page *home = find_page(S("index"));
      Str start = home && home->path[l].n ? home->path[l] : text("/%.*s/", ARG(locales[l]));
      Build b = {.locale = l, .file = ""};
      Buf out = {0};
      add(&out, text("{\n  \"name\": \"%.*s\",\n  \"short_name\": \"%.*s\",\n  \"description\": \"%.*s\",\n  \"start_url\": \"%.*s\",\n",
                     ARG(translation(l, "site.name", "meta.title", OWN("name", "Website"))),
                     ARG(translation(l, "site.short_name", "meta.short_title", OWN("short_name", "Website"))),
                     ARG(translation(l, "site.description", "meta.description", OWN("description", ""))), ARG(start)));
      add(&out, text("  \"display\": \"%.*s\",\n  \"background_color\": \"%.*s\",\n  \"theme_color\": \"%.*s\",\n  \"lang\": \"%.*s\",\n",
                     ARG(OWN("display", "standalone")), ARG(OWN("background_color", "#ffffff")), ARG(OWN("theme_color", "#ffffff")),
                     ARG(locales[l])));
      add(&out, text("  \"dir\": \"%.*s\",\n  \"scope\": \"%.*s\",\n  \"icons\": ", ARG(variable(&b, NULL, S("direction")).text), ARG(start)));
      if (icons && icons->type == '[') add_json(&out, icons);
      else add(&out, S("[{\"src\":\"/assets/images/favicon/android-chrome-192x192.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"},"
                       "{\"src\":\"/assets/images/favicon/android-chrome-384x384.png\",\"sizes\":\"384x384\",\"type\":\"image/png\"}]"));
      add(&out, S("}\n"));
      write_extra(text("dist/%.*s/site.webmanifest", ARG(folder_of(l))).p, as_str(out));
    }
#undef OWN
  }
}

// ---- What the last build made, in STATE
//
//   = 0123456789abcdef 0123456789abcdef 0123456789abcdef    when the build started, the stamps of what is shared, and then by language
//   L dist/en/a.html < a.md\t0123456789abcdef\t0123456789abcdef    a page; L: it lists others, or -
//                  and when one does, a stamp of what lists show of this page
//   + robots.txt\t0123456789abcdef    of public/: links to these are left alone

#define STATE ".plumelet/pages"
#define UNFINISHED ".plumelet/unfinished"

static Str page_list(void) {
  Buf list = {0};
  reserve(&list, page_count * 180);
  int some = 0;
  for (size_t i = 0; i < page_count; i++) for (int l = 0; l < locale_count; l++) some |= pages[i].lists[l];
  add_char(&list, '='), add_stamp(&list, ' ', started), add_stamp(&list, ' ', shared_stamp);
  for (int l = 0; l < locale_count; l++) add_stamp(&list, ' ', language_stamp[l]);
  add_char(&list, '\n');
  for (size_t i = 0; i < page_count; i++) {
    Page *page = &pages[i];
    for (int l = 0; l < locale_count; l++) {
      if (!page->file[l].n || !page->path[l].n) continue;
      add(&list, mistaken[i * locale_count + l] & OF_LAYOUT ? page->lists[l] ? S("Q ") : S("? ") : mistaken[i * locale_count + l] ? page->lists[l] ? S("K ") : S("! ") : page->lists[l] ? S("L ") : S("- "));
      add(&list, outputs[i * locale_count + l]), add(&list, S(" < ")), add(&list, page->file[l]);
      add_stamp(&list, '\t', stamps[i * locale_count + l]);
      if (!some) { add_char(&list, '\n'); continue; }
      // As lists read it, if they did: it may have changed since
      int first = 0;
      while (!same(page->file[first], page->file[l])) first++;
      Front *front = &fronts[i * locale_count + first];
      add_stamp(&list, '\t', front->is_read ? front->stamp : front_stamps[i * locale_count + l]), add_char(&list, '\n');
    }
  }
  for (size_t i = 0; i < public_files.count; i++) {
    add(&list, S("+ ")), add(&list, public_files.items[i]), add_stamp(&list, '\t', public_stamps[i]), add_char(&list, '\n');
  }
  return as_str(list);
}

// The output in such a line, without its stamp
static Str output_in(Str line) {
  if (line.n < 2) return S("");
  if (*line.p == '+') return text("dist/%.*s", ARG(from(line, 2)));
  const char *arrow = find_text(line.p, line.n, " < ", 3);
  return *line.p != '=' && arrow ? (Str){line.p + 2, arrow - line.p - 2} : S("");
}

// Whether the line begins like this, and goes past it
static int goes_past(Str *line, Str s) {
  if (!starts(*line, s)) return 0;
  *line = from(*line, s.n);
  return 1;
}

// With its folders, when nothing else is in them: servers answer otherwise for those
static void remove_output(Str path) {
  char *file = (char *)text("%.*s", ARG(path)).p;
  if (unlink(file)) return;
  printf("removed %.*s\n", ARG(path));
  for (char *slash; (slash = strrchr(file, '/')) && slash > file + 4;) { // dist/ stays
    *slash = 0;
    if (rmdir(file)) return;
  }
}

static void make_extras(void) {
  char today[16];
  time_t now = time(NULL);
  strftime(today, sizeof(today), "%Y-%m-%d", gmtime(&now));
  int64_t unused = 0;
  uint64_t stamp = shared_stamp;
  for (int l = 0; l < locale_count; l++) mix(&stamp, language_stamp[l]);
  mix_feeds(&stamp);
  mix(&stamp, hash(str(today)));
  mix(&stamp, stamp_of("public/site.webmanifest", &unused));
  Buf old = {0};
  read_into(&old, EXTRAS, 0);
  Str rest = as_str(old), first = next_line(&rest), before = rest;
  int right = !make_all && !remake && take_stamp(&first) == stamp;
  while (right && rest.n) {
    Str line = next_line(&rest);
    uint64_t was = take_stamp(&line);
    right = was && was == stamp_of(zero_ended(line), &unused);
  }
  if (right) return;
  make_all_extras(today);
  while (before.n) { // those that are no longer made
    Str line = next_line(&before);
    take_stamp(&line);
    int is_kept = !starts(line, S("dist/")) || find_text(line.p, line.n, "..", 2);
    for (size_t i = 0; i < extras.count && !is_kept; i++) is_kept = same(extras.items[i], line);
    for (size_t i = 0; i < page_count * locale_count && !is_kept; i++) is_kept = same(outputs[i], line);
    for (size_t i = 0; i < public_files.count && !is_kept; i++) is_kept = same(from(line, 5), public_files.items[i]);
    if (!is_kept) remove_output(line);
  }
  Buf list = {0};
  add_stamp(&list, '=', stamp), add_char(&list, '\n');
  for (size_t i = 0; i < extras.count; i++) add(&list, extras.items[i]), add_stamp(&list, '\t', stamp_of(extras.items[i].p, &unused)), add_char(&list, '\n');
  write_changed(EXTRAS, as_str(list));
}

static pthread_mutex_t look_lock = PTHREAD_MUTEX_INITIALIZER;
static void look_at_page(void *unused, size_t i) {
  (void)unused;
  Page *page = &pages[i];
  int64_t newest = 0;
  int changed = 0, same_front = 0;
  for (int l = 0; l < locale_count; l++) {
    if (!page->file[l].n || !page->path[l].n) continue;
    if (as_before(S("src/pages/"), page->file[l])) continue;
    Look look = look_at_source(i, l, NULL);
    size_t at = i * locale_count + l;
    if (look.stamp && look.stamp != stamps_before[at]) {
      if (!page->markdown[l]) continue; // not in lists
      int first = 0;
      while (!same(page->file[first], page->file[l])) first++;
      Front *front = &fronts[i * locale_count + first];
      if (!front->is_read) read_front(front, page, l);
      if (front->stamp == fronts_before[at]) { same_front = 1; continue; }
    }
    changed |= look.stamp != stamps_before[at];
    if (look.time > newest) newest = look.time;
  }
  pthread_mutex_lock(&look_lock);
  listed_changed |= changed, some_same_front |= same_front;
  if (newest > newest_page) newest_page = newest;
  pthread_mutex_unlock(&look_lock);
}

// All pages are made again when one was added, renamed or removed: links to it
// change. Removed ones are deleted.
static void name_output(void *with, size_t i) {
  (void)with;
  for (int l = 0; l < locale_count; l++) if (pages[i].file[l].n && pages[i].path[l].n) outputs[i * locale_count + l] = output_of(&pages[i], l);
}
static struct { Str *lines; char *lists; int is_other; } was; // in STATE; is_other: some line is for another page
static void compare_line(void *with, size_t i) {
  (void)with;
  if (!outputs[i].n) return;
  Str line = was.lines[i];
  uint64_t stamp = take_stamp(&line), first_one = take_stamp(&line);
  if (first_one) fronts_before[i] = stamp, stamp = first_one;
  char kind = line.n ? *line.p : 0;
  was.lists[i] = kind == 'L' || kind == 'K' || kind == 'Q', stamps_before[i] = stamp;
  mistaken_before[i] = kind == '?' || kind == 'Q' ? 1 | OF_LAYOUT : kind == '!' || kind == 'K';
  if (!(was.lists[i] || mistaken_before[i] || kind == '-') || !goes_past(&line, (Str){line.p, 2}) || !goes_past(&line, outputs[i]) || !goes_past(&line, S(" < ")) ||
      !same(line, pages[i / locale_count].file[i % locale_count])) SHARE(was.is_other, 1);
}
static void compare_with_last(void) {
  size_t each = page_count * locale_count;
  public_files = sorted_files("public", 1);
  stamps = alloc((each + 1) * sizeof(*stamps)), stamps_before = alloc((each + 1) * sizeof(*stamps));
  public_stamps = alloc((public_files.count + 1) * sizeof(*stamps)), public_before = alloc((public_files.count + 1) * sizeof(*stamps));
  front_stamps = alloc((each + 1) * sizeof(*stamps)), fronts_before = alloc((each + 1) * sizeof(*stamps));
  made_now = alloc(each + 1), mistaken = alloc(each + 1), mistaken_before = alloc(each + 1);
  outputs = alloc((each + 1) * sizeof(*outputs)), sources = alloc((each + 1) * sizeof(*sources)), fronts = alloc((each + 1) * sizeof(*fronts));
  in_parallel(page_count, 1024, name_output, NULL);
  Buf old = {0};
  struct stat dist;
  if (!read_into(&old, STATE, 0) || stat("dist", &dist)) make_all = 1; // there is nothing to compare with
  read_into(&old, UNFINISHED, 0);
  Str a = as_str(old), first = a.n ? next_line(&a) : S("");
  for (int l = locale_count - 1; l >= 0; l--) remake_language[l] = take_stamp(&first) != language_stamp[l], state_changed |= remake_language[l];
  if (take_stamp(&first) != shared_stamp) remake = state_changed = 1;
  started_before_this = page_count * locale_count > MANY ? take_stamp(&first) : (take_stamp(&first), 0);
  if (!same(first, S("="))) remake = state_changed = 1;

  // The same lines as page_list() would make, but for the stamps?
  was.is_other = make_all, was.lists = alloc(each + 1);
  was.lines = alloc((each + 1) * sizeof(Str));
  for (size_t i = 0; i < each && !make_all; i++) if (outputs[i].n) was.lines[i] = next_line(&a);
  if (!make_all) in_parallel(each, 1024, compare_line, NULL);
  int changed = was.is_other;
  char *lists = was.lists;
  for (size_t i = 0; i < public_files.count && !changed; i++) {
    Str line = next_line(&a);
    public_before[i] = take_stamp(&line);
    changed = !goes_past(&line, S("+ ")) || !same(line, public_files.items[i]);
  }
  if (changed || a.n) {
    remake = state_changed = 1;
    memset(stamps_before, 0, each * sizeof(*stamps)), memset(fronts_before, 0, each * sizeof(*stamps)), memset(mistaken_before, 0, each); // may be of others
    List names = {0};
    Str now = page_list();
    for (Str s = old.n ? now : S(""); s.n;) {
      Str line = next_line(&s);
      take_stamp(&line), push(&names, output_in(line));
    }
    if (names.count) qsort(names.items, names.count, sizeof(Str), by_text);
    for (Str s = as_str(old); s.n;) {
      Str line = next_line(&s);
      take_stamp(&line);
      Str path = output_in(line);
      // Only what is inside, whatever the file says
      if (!starts(path, S("dist/")) || find_text(path.p, path.n, "..", 2)) continue;
      if (names.count && bsearch(&path, names.items, names.count, sizeof(Str), by_text)) continue;
      remove_output(path);
    }
    write_file(UNFINISHED, now), unlink(STATE); // until this build is done
    return;
  }
  for (size_t i = 0; i < each && !remake; i++) {
    if (mistaken_before[i] & OF_LAYOUT && look_at_source(i / locale_count, i % locale_count, NULL).stamp != stamps_before[i]) remake = state_changed = 1;
  }
  // The same pages: which of them list others, and so change with them
  int some = 0;
  for (size_t i = 0; i < each; i++) some |= pages[i / locale_count].lists[i % locale_count] = lists[i];
  if (some) in_parallel(page_count, 32, look_at_page, NULL);
}
