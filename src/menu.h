// menu.h: pages from a folder, in routes.config.json. Included by plumelet.c.
//
//   { "section": "Guide", "folder": "guide" }   those in src/pages/guide, and in the
//                                               folders in it, which are inner sections
//   { "folder": "guide" }                       the same, with the name from its page
//   { "folder": "." }                           all: each folder is a section
//
// What is listed by hand comes first, and only once. In a folder first the page of
// the folder itself (guide.md or guide/index.md), then those with `order: 1` in the
// frontmatter, then the others by name.

typedef struct { Str key, first, *file; } Source; // `file`: by language, as in Page; `first`: of its files, which are in order
static Source *page_sources;
static Names source_keys, listed_keys, listed_folders;

static Str without_language(Str key, int *own) { // of src/pages/about.fr.md
  *own = -1;
  for (int l = 0; l < locale_count && *own < 0; l++) {
    if (key.n > locales[l].n && ends(key, locales[l]) && key.p[key.n - locales[l].n - 1] == '.') *own = l;
  }
  if (*own >= 0) key.n -= locales[*own].n + 1;
  return key;
}
static int is_tag_template(Str key) { return same(key, S("[tag]")) || ends(key, S("/[tag]")); }

static void find_sources(const List *files) {
  page_sources = alloc((files->count + 1) * sizeof(Source));
  for (size_t i = 0; i < files->count; i++) {
    Str file = files->items[i], key = file;
    int own;
    if (!ends(key, S(".md")) && !ends(key, S(".html"))) continue;
    if (!is_dev && found_in(&drafts, file) >= 0) continue;
    key.n -= ends(key, S(".md")) ? 3 : 5;
    key = without_language(key, &own);
    if (same(key, S("404")) || is_tag_template(key)) continue;
    int at = found_in(&source_keys, key);
    if (at < 0) {
      at = source_keys.list.count;
      add_name(&source_keys, key);
      page_sources[at] = (Source){key, file, alloc((locale_count + 1) * sizeof(Str))};
    }
    page_sources[at].file[own < 0 ? locale_count : own] = file;
  }
  for (size_t i = 0; i < source_keys.list.count; i++) {
    Str *file = page_sources[i].file;
    for (int l = 0; l < locale_count; l++) if (!file[l].n) file[l] = file[locale_count];
  }
}

static Str folder_in(Json *r) {
  Str s = text_for(get(r, S("folder")), S(""));
  while (starts(s, S("./"))) s = from(s, 2);
  while (s.n && ends(s, S("/"))) s.n--;
  return same(s, S(".")) ? S("") : s;
}
// Whether a folder is named in there; and what is listed by hand, wherever it is
static int find_listed(Json *routes) {
  int some = 0;
  for (Json *r = routes ? routes->child : NULL; r; r = r->next) {
    if (get(r, S("folder"))) some = 1, add_name(&listed_folders, folder_in(r));
    if (get(r, S("pages"))) some |= find_listed(get(r, S("pages")));
    else if (get(r, S("key"))) add_name(&listed_keys, text_for(get(r, S("key")), S("")));
  }
  return some;
}

// "getting-started": "Getting started"
static Str name_of_file(Str key) {
  const char *slash = memrchr(key.p, '/', key.n);
  if (slash) key = from(key, slash + 1 - key.p);
  char *s = zero_ended(key);
  for (size_t i = 0; i < key.n; i++) if (s[i] == '-' || s[i] == '_') s[i] = ' ';
  if (key.n && *s >= 'a' && *s <= 'z') *s -= 32;
  return (Str){s, key.n};
}
static Source *source_with(Str key) {
  int at = found_in(&source_keys, key);
  return at < 0 ? NULL : &page_sources[at];
}
static Source *page_of_folder(Str folder) {
  Source *page = source_with(folder);
  return page ? page : source_with(GLUE(folder, S("/index")));
}
static Str title_in_menu(Source *page, int l) {
  Brief *brief = page->file[l].n ? brief_of(page->file[l]) : NULL;
  return brief && brief->title.n ? brief->title : name_of_file(page->key);
}
static double order_of(Source *page) {
  for (int l = locale_count; page && l >= 0; l--) { // that of the file for all languages, or of the first that has one
    Brief *brief = page->file[l].n ? brief_of(page->file[l]) : NULL;
    if (!brief || !brief->order.n) continue;
    char *end, *s = zero_ended(brief->order);
    double order = strtod(s, &end);
    if (end == s || *end || order != order) fail("src/pages/%.*s: the order in a menu is a number, not \"%s\"", ARG(page->file[l]), s);
    return order;
  }
  return 1e300;
}

typedef struct { Str key; Source *page; double order; int is_folder, comes_after; } InFolder; // of a folder; `page`: its own
static int by_order(const void *a, const void *b) {
  const InFolder *x = a, *y = b;
  if (x->comes_after != y->comes_after) return x->comes_after - y->comes_after;
  if (x->order != y->order) return x->order < y->order ? -1 : 1;
  return compare(x->key, y->key);
}

typedef Str Names2[2][LOCALES]; // of the sections around a page, by level
static void place_page(Source *source, Names2 names, int depth) {
  if (found_in(&listed_keys, source->key) >= 0) return;
  Page *page = page_with(source->key);
  if (page->is_listed) return;
  page->hidden = 0, page->is_listed = 1;
  mix(&shared_stamp, hash(source->key));
  // guide/index.md is at /guide, unless that is guide.md
  Str path = same(source->key, S("index")) ? S("") : source->key;
  if (ends(path, S("/index")) && !source_with((Str){path.p, path.n - 6})) path.n -= 6;
  for (int l = 0; l < locale_count; l++) {
    page->title[l] = S("");
    if (!source->file[l].n) continue;
    page->title[l] = title_in_menu(source, l);
    page->path[l] = GLUE(bases[l], S("/"), path);
    if (depth) page->section[l] = names[0][l];
    if (depth == 2) page->group[l] = names[1][l];
    // In the menu of all pages: they are made again when it changes
    mix(&shared_stamp, hash(page->title[l])), mix(&shared_stamp, hash(page->section[l])), mix(&shared_stamp, hash(page->group[l]));
  }
}

static void name_of_folder(Str folder, Names2 names, int depth) {
  Source *page = page_of_folder(folder);
  for (int l = 0; l < locale_count; l++) names[depth][l] = page ? title_in_menu(page, l) : name_of_file(folder);
}

// `depth`: of the sections that the pages are in
static void place_folder(Str folder, Names2 names, int depth) {
  Str before = folder.n ? GLUE(folder, S("/")) : S("");
  size_t low = 0, high = source_keys.list.count;
  while (low < high) {
    size_t half = (low + high) / 2;
    if (compare(page_sources[half].first, before) < 0) low = half + 1;
    else high = half;
  }
  for (high = low; high < source_keys.list.count && starts(page_sources[high].first, before);) high++;
  InFolder *entries = alloc((high - low + 1) * sizeof(InFolder));
  size_t count = 0;
  Names folders = {0};
  for (size_t i = low; i < high; i++) {
    Str rest = from(page_sources[i].key, before.n);
    const char *slash = rest.n ? memchr(rest.p, '/', rest.n) : NULL;
    if (!slash) continue;
    Str inner = {page_sources[i].key.p, before.n + (slash - rest.p)};
    if (found_in(&folders, inner) >= 0) continue;
    add_name(&folders, inner);
    if (found_in(&listed_folders, inner) >= 0) continue;
    Source *page = page_of_folder(inner);
    // In a section the pages without an inner one are first: after one they would seem to be in it
    entries[count++] = (InFolder){inner, page, order_of(page), 1, depth ? 2 : 1};
  }
  if (folder.n && source_with(folder)) place_page(source_with(folder), names, depth);
  for (size_t i = low; i < high; i++) {
    Source *page = &page_sources[i];
    Str rest = from(page->key, before.n);
    if ((rest.n && memchr(rest.p, '/', rest.n)) || found_in(&folders, page->key) >= 0) continue; // that one is the page of its folder
    entries[count++] = (InFolder){page->key, page, order_of(page), 0, !same(rest, S("index"))};
  }
  if (count) qsort(entries, count, sizeof(InFolder), by_order);
  for (size_t i = 0; i < count; i++) {
    if (!entries[i].is_folder) { place_page(entries[i].page, names, depth); continue; }
    if (depth < 2) name_of_folder(entries[i].key, names, depth);
    place_folder(entries[i].key, names, depth < 2 ? depth + 1 : 2);
  }
}
