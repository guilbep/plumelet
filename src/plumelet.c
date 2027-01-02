// plumelet.c: builds a site with the folders of vite-ssr-i18n-basic, natively.
//
//   plumelet [folder] [--all]
//   plumelet dev [folder] [--port 5173]    serves it, and builds at each change
//
// Pages are .md, or .html templates. A page is left alone when neither its source
// nor anything shared changed since; --all makes them all.
#include "base.h"
#include "html.h"
#include "markdown.h"
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include "template.h"
#include <pthread.h>
#include <time.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#define LOCALES 16
#define VERSION "0.1.8"
#define THREADS 64

typedef struct {
  Str key, priority;
  Str *file, *path, *title;    // by language; `file`: its own, or the one for all
  Str *section, *group;        // also: where it is in the navigation
  char *markdown, *own, *lists; // also; `own`: that file is for it alone; `lists`: it has a list of other pages
  int hidden, general;         // `general`: there is a file for all languages
  int is_listed;               // in routes.config.json
} Page;
typedef struct { Str name, value; } Field;
typedef struct { Field *items; size_t count, room; } Fields;
typedef struct { Str title, path, key, date; Fields data; } Item; // of a menu, or a list of pages

static Str site_url, default_layout, locales[LOCALES], bases[LOCALES];
static int locale_count, default_locale, rewrite_links = 1;
static Json *data[LOCALES], *settings; // settings: site.json
static Page *pages;
static size_t page_count, page_room;
static int *page_index; // by key: open addressing, 0 is empty, else its place + 1
static size_t index_room;
// What changed since the last build: see compare_with_last(). The stamps are of
// the files that any page may use, or any page of a language.
static uint64_t shared_stamp, language_stamp[LOCALES], asset_stamp;
static int64_t shared_time, language_time[LOCALES], asset_time, newest_page; // of the newest of them
static int some_same_front; // a page changed, but not what lists show of it
static Str *outputs; // of each page, by language
static uint64_t *stamps, *stamps_before; // the same, of its source
static int64_t started, started_before_this; // when this build and the one that wrote STATE did, by the clock of files
static uint64_t *front_stamps, *fronts_before; // the same, of what lists show of it
// Pages with a link to nothing are made again by the next build, which so reports
// it again. Those of this build, and of the last. `making`: the one that a thread
// is at, + 1. Other mistakes may come from what pages share: after those
// (`all_mistaken`) it makes them all.
static char *mistaken, *mistaken_before, all_mistaken, *made_now;
static PER_THREAD size_t making;
static void mistake(void) { *(making ? &mistaken[making - 1] : &all_mistaken) |= 1; }
// The mistake is in its layout, which is only looked at with the first page that has
// it: when that one changes, others may still have it, and so all are made
enum { OF_LAYOUT = 2 };
static int make_all, remake, remake_language[LOCALES], listed_changed, state_changed;
static int is_dev; // `plumelet dev`
// In dev: what changed since the last build, when the system told it all. The
// others are as they were, and are not looked at.
static Names told;
static int all_told;
static uint64_t state_stamp; // of STATE, as the last build left it
static int as_before(Str folder, Str name) { return all_told && found_in(&told, GLUE(folder, name)) < 0; }
static List public_files; static uint64_t *public_stamps, *public_before;
static Names asset_names; static List asset_texts, asset_paths;
static pthread_mutex_t asset_lock = PTHREAD_MUTEX_INITIALIZER;

static void add_asset(Str name, Str text, Str path) { // the last of a name wins
  int at = found_in(&asset_names, name);
  if (at < 0) add_name(&asset_names, name), push(&asset_texts, text), push(&asset_paths, path);
  else asset_texts.items[at] = text, asset_paths.items[at] = path;
}
static int read_beside(Buf *b, Str path);
static Str srcset_of(Str asset);
static Str asset_text(size_t i) { // pictures are only read when a page wants one inside
  pthread_mutex_lock(&asset_lock);
  if (!asset_texts.items[i].p) {
    Buf b = {0};
    if (!starts(asset_names.list.items[i], S("/pages/")) || !read_beside(&b, asset_paths.items[i])) read_into(&b, text("dist%.*s", ARG(asset_paths.items[i])).p, 0);
    asset_texts.items[i] = b.p ? as_str(b) : S("");
  }
  Str s = asset_texts.items[i];
  pthread_mutex_unlock(&asset_lock);
  return s;
}

// A page's path, where HTML or XML has an address: pages may be named as people
// do. `&` is for the one who writes it.
static Str address(Page *page, int l) {
  Str path = page->path[l];
  size_t i = 0;
  while (i < path.n && !strchr(" \"<>%?#", path.p[i])) i++;
  if (i == path.n) return path;
  Buf b = {0};
  for (i = 0; i < path.n; i++) {
    if (strchr(" \"<>%?#", path.p[i])) add(&b, text("%%%02X", path.p[i]));
    else add_char(&b, path.p[i]);
  }
  return as_str(b);
}

// ---- On all processors

static int processors(void) {
#ifdef __TINYC__
  return 1;
#endif
  static long n;
  if (n) return n;
  n = sysconf(_SC_NPROCESSORS_ONLN);
#ifdef __linux__ // a container may be allowed less than the machine has
  cpu_set_t allowed;
  if (!sched_getaffinity(0, sizeof(allowed), &allowed)) n = CPU_COUNT(&allowed);
  FILE *f = n > 2 ? fopen("/sys/fs/cgroup/cpu.max", "r") : NULL;
  long time, of;
  if (f && fscanf(f, "%ld %ld", &time, &of) == 2 && of > 0 && (time + of - 1) / of < n) n = (time + of - 1) / of;
  if (f) fclose(f);
#endif
  return n = n < 1 ? 1 : n > THREADS ? THREADS : n;
}
typedef struct { void (*each)(void *, size_t); void *with; size_t count, step; int next; } Work;
static void *do_work(void *arg) {
  Work *work = arg;
  for (size_t at; (at = (size_t)NEXT(work->next) * work->step) < work->count;) {
    for (size_t i = at; i < at + work->step && i < work->count; i++) work->each(work->with, i);
  }
  return NULL;
}
// `step`: how many to take at a time; a thread is worth it for four times as many
static void in_parallel(size_t count, size_t step, void (*each)(void *, size_t), void *with) {
  Work work = {each, with, count, step, 0};
  pthread_t ids[THREADS];
  int threads = processors();
  if ((size_t)threads > count / (step * 4) + 1) threads = count / (step * 4) + 1;
  for (int i = 1; i < threads; i++) if (pthread_create(&ids[i], NULL, do_work, &work)) fail("cannot start a thread");
  do_work(&work);
  for (int i = 1; i < threads; i++) pthread_join(ids[i], NULL);
}

// What files are like now, in `folder`
typedef struct { Str folder; const List *list; Look *looks; } Looks;
static void look_at_file(void *with, size_t i) {
  Looks *looks = with;
  looks->looks[i] = look_at(GLUE(looks->folder, looks->list->items[i]).p);
}
static Look *look_at_all(Str folder, const List *list) {
  Looks looks = {folder, list, alloc((list->count + 1) * sizeof(Look))};
  in_parallel(list->count, 32, look_at_file, &looks);
  return looks.looks;
}

// As files_in(), for many: folder by folder, and side by side once that helps
typedef struct { const char *root; const List *folders; List *lists; } Listing;
static void list_folder(void *with, size_t i) {
  Listing *listing = with;
  find_files(&listing->lists[i], listing->root, listing->folders->items[i], 0, NULL);
  sort_texts(&listing->lists[i]);
}
static List many_files_in(const char *root) {
  List list = {0}, folders = {0};
  push(&folders, S(""));
  for (size_t at = 0; at < folders.count; at++) {
    size_t left = folders.count - at;
    if (list.count > 256 && left > 1) {
      // In the order of the folders, mostly all files are in order too
      List rest = {folders.items + at, left, left}, *lists = alloc(left * sizeof(List));
      sort_texts(&rest);
      in_parallel(left, 1, list_folder, &(Listing){root, &rest, lists});
      for (size_t i = 0; i < left; i++) for (size_t k = 0; k < lists[i].count; k++) push(&list, lists[i].items[k]);
      break;
    }
    find_files(&list, root, folders.items[at], 0, &folders);
  }
  sort_texts(&list);
  return list;
}

// ---- Pages

static size_t place_of(Str key) {
  uint64_t h = hash(key);
  for (size_t i = h & (index_room - 1);; i = (i + 1) & (index_room - 1)) {
    if (!page_index[i] || same(pages[page_index[i] - 1].key, key)) return i;
  }
}
static Page *find_page(Str key) {
  int at = page_index[place_of(key)];
  return at ? &pages[at - 1] : NULL;
}
static Page new_page(Str key) {
  size_t n = locale_count;
  Str *texts = alloc(5 * n * sizeof(Str) + 3 * n);
  char *flags = (char *)(texts + 5 * n);
  return (Page){.key = key, .hidden = 1, .file = texts, .path = texts + n, .title = texts + 2 * n,
                .section = texts + 3 * n, .group = texts + 4 * n,
                .markdown = flags, .own = flags + n, .lists = flags + 2 * n};
}
static void room_for_pages(size_t count) {
  if (count * 2 > index_room) {
    if (!index_room) index_room = 1024;
    while (count * 2 > index_room) index_room *= 2;
    page_index = alloc(index_room * sizeof(int));
    for (size_t i = 0; i < page_count; i++) page_index[place_of(pages[i].key)] = i + 1;
  }
}
static Page *page_with(Str key) {
  room_for_pages(page_count + 1);
  size_t at = place_of(key);
  if (page_index[at]) return &pages[page_index[at] - 1];
  if (page_count == page_room) pages = realloc(pages, (page_room = page_room * 2 + 64) * sizeof(Page));
  pages[page_count] = new_page(key);
  page_index[at] = ++page_count;
  return &pages[page_count - 1];
}

// Images and documents may be next to the pages. Only what is surely meant to be
// online: a draft or a copy that an editor left there is not.
static List beside_pages;
static int is_shown_beside(Str file) {
  static const char *const kinds[] = {"png", "jpg", "jpeg", "webp", "avif", "gif", "svg", "pdf", "csv", "zip", "mp3", "mp4", "webm", "docx", "xlsx", "pptx", "odt", "ods", "odp"};
  const char *slash = memrchr(file.p, '/', file.n), *dot = memrchr(file.p, '.', file.n);
  if (!dot || dot < slash || (slash ? slash[1] : *file.p) == '.') return 0;
  Str kind = from(file, dot + 1 - file.p);
  for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds); i++) if (kind.n == strlen(kinds[i]) && !strncasecmp(kind.p, kinds[i], kind.n)) return 1;
  return 0;
}

static void mix(uint64_t *all, uint64_t stamp);

// `"folders": true`: each page is in a folder, `/about/` and about/index.html,
// which a host serves that knows nothing of `/about`.
static int makes_folders;
static int is_on(Json *site, const char *name) { Json *v = get(site, str(name)); return v && is(v, "true"); }
static void paths_as_folders(void) {
  for (size_t i = 0; i < page_count; i++) {
    for (int l = 0; l < locale_count; l++) {
      Str *p = &pages[i].path[l];
      if (p->n && !ends(*p, S("/")) && !ends(*p, S(".html")) && !same(pages[i].key, S("404"))) *p = GLUE(*p, S("/"));
    }
  }
}

static Str output_of(Page *page, int l) {
  Str p = page->path[l];
  int is_folder = makes_folders && ends(p, S("/"));
  if (starts(p, S("/"))) p = from(p, 1);
  if (ends(p, S("/"))) p.n--;
  if (!p.n) p = S("index"), is_folder = 0;
  if (is_folder) return GLUE(S("dist/"), p, S("/index.html"));
  for (int i = 0; i < locale_count; i++) if (same(p, locales[i])) return GLUE(S("dist/"), p, S("/index.html"));
  return GLUE(S("dist/"), p, ends(p, S(".html")) ? S("") : S(".html"));
}

// What the source of a page is like: looked at once in a build, and before it is
// read, by whatever comes first. Otherwise a file that is saved in between would
// have its new stamp next to what was read before, and stay like that.
enum { AT_A_TIME = 16 };
static Look *sources; // by page and language; of a shared file, at the first one that has it
static Look look_at_source(size_t i, int l, Look *known) {
  // A lock for the pages that a thread takes at a time: others seldom wait for it
  static struct { _Alignas(64) pthread_mutex_t lock; } locks[16] = {[0 ... 15] = {PTHREAD_MUTEX_INITIALIZER}};
  pthread_mutex_t *lock = &locks[i / AT_A_TIME % 16].lock;
  Page *page = &pages[i];
  int first = 0;
  while (!same(page->file[first], page->file[l])) first++;
  Look *look = &sources[i * locale_count + first];
  if (LATEST(look->stamp)) return *look; // which comes last
  pthread_mutex_lock(lock);
  if (!look->stamp) {
    Look found = known ? *known : look_at(GLUE(S("src/pages/"), page->file[l]).p);
    look->size = found.size, look->time = found.time;
    SHARE(look->stamp, found.stamp);
  }
  pthread_mutex_unlock(lock);
  return *look;
}

#include "fields.h"
#include "drafts.h"

// From the frontmatter, or else the first `# heading`
static Str title_of(Fields *fields, Str body, Str otherwise) {
  Str title = field(fields, S("title"));
  if (title.p) return title;
  const char *p = body.p, *end = body.p + body.n;
  while (p && p < end) {
    const char *stop = memchr(p, '\n', end - p);
    Str line = {p, (stop ? stop : end) - p};
    if (line.n > 1 && *p == '#' && blank(p[1]) && trim(from(line, 1)).n) return trim(from(line, 1));
    p = stop ? stop + 1 : NULL;
  }
  return otherwise;
}

static void add_stamp(Buf *b, char before, uint64_t stamp) {
  char hex[17] = {before};
  for (int i = 16; i; i--, stamp >>= 4) hex[i] = "0123456789abcdef"[stamp & 15];
  add(b, (Str){hex, 17});
}

// Takes the stamp from the end of a line; 0: it has none
static uint64_t take_stamp(Str *line) {
  if (line->n < 17) return 0;
  uint64_t stamp = 0;
  for (size_t i = line->n - 16; i < line->n; i++) {
    char c = line->p[i];
    if (c >= '0' && c <= '9') stamp = stamp << 4 | (c - '0');
    else if (c >= 'a' && c <= 'f') stamp = stamp << 4 | (c - 'a' + 10);
    else return 0;
  }
  line->n -= 17;
  return stamp;
}

typedef struct { Item *items; size_t count; } Items;

// The newest first by their date, then by name
static int by_date(const void *a, const void *b) {
  Item *x = (Item *)a, *y = (Item *)b;
  int order = compare(y->date, x->date);
  return order ? order : compare(x->key, y->key);
}
typedef struct { Str folder; int l; Items items; Page **pages; } Listed;
// What lists show of a page, read once for all lists and languages. Those wait for
// each other, and in one of them no page comes twice.
typedef struct { int is_read; Fields fields; Str title; uint64_t stamp; } Front;
// Of all that lists can show of a page: when it stays the same, so do they
static uint64_t front_stamp(Str fields, Str title) { uint64_t h = hash(fields) * 31 ^ hash(title); return h + !h; }
static Front *fronts; // by page and language; of a shared file, at the first one that has it
static pthread_mutex_t lists_lock = PTHREAD_MUTEX_INITIALIZER;
static void read_front(Front *front, Page *page, int l) {
  static PER_THREAD Buf b;
  b.n = 0;
  read_into(&b, GLUE(S("src/pages/"), page->file[l]).p, 1);
  unix_lines(&b);
  Str source = as_str(b), kept = {0};
  size_t at = read_fields(source, &front->fields, page->file[l]);
  if (at) { // the fields point into it
    kept = (Str){zero_ended((Str){source.p, at}), at};
    at = read_fields(kept, &front->fields, page->file[l]);
  }
  Str title = title_of(&front->fields, from(source, at), page->key);
  int is_in_page = title.p >= source.p && title.p < source.p + source.n;
  front->title = is_in_page ? (Str){zero_ended(title), title.n} : title;
  front->stamp = front_stamp((Str){source.p, at}, title);
  front->is_read = 1;
}
static void read_item(void *listed, size_t i) {
  Listed *list = listed;
  Page *page = list->pages[i];
  int first = 0;
  while (!same(page->file[first], page->file[list->l])) first++;
  Front *front = &fronts[(page - pages) * locale_count + first];
  look_at_source(page - pages, list->l, NULL);
  if (!front->is_read) read_front(front, page, list->l);
  list->items.items[i] = (Item){.key = page->key, .path = address(page, list->l), .data = front->fields, .title = front->title, .date = field(&front->fields, S("date"))};
}
static Items pages_in(Str folder, int l) { // read once, for all that list them
  static Listed *lists;
  static size_t list_count;
  pthread_mutex_lock(&lists_lock);
  for (size_t i = 0; i < list_count; i++) {
    if (lists[i].l != l || !same(lists[i].folder, folder)) continue;
    Items items = lists[i].items;
    pthread_mutex_unlock(&lists_lock);
    return items;
  }
  Listed list = {.folder = folder, .l = l, .pages = alloc((page_count + 1) * sizeof(Page *))};
  Str prefix = text("%.*s/", ARG(folder));
  for (size_t i = 0; i < page_count; i++) {
    if (pages[i].markdown[l] && pages[i].file[l].n && starts(pages[i].key, prefix)) list.pages[list.items.count++] = &pages[i];
  }
  list.items.items = alloc((list.items.count + 1) * sizeof(Item));
  in_parallel(list.items.count, 32, read_item, &list);
  qsort(list.items.items, list.items.count, sizeof(Item), by_date);
  lists = realloc(lists, (list_count + 1) * sizeof(*lists));
  lists[list_count++] = list;
  pthread_mutex_unlock(&lists_lock);
  return list.items;
}
#include "briefs.h"
#include "menu.h"

// `names`: of the sections around these routes, which are of two levels
static void load_routes(Json *routes, Names2 names, int depth) {
  for (Json *r = routes ? routes->child : NULL; r; r = r->next) {
    Json *path = get(r, S("path")), *inside = get(r, S("pages")), *section = get(r, S("section"));
    int has_folder = get(r, S("folder")) != NULL;
    if (inside || has_folder) {
      Str folder = has_folder ? folder_in(r) : S("");
      int is_section = section || inside || folder.n;
      if (is_section && depth == 2) fail("routes.config.json: sections are at most two levels deep");
      if (!section && is_section && !folder.n) fail("routes.config.json: `pages` needs a `section`, its name");
      if (section) for (int l = 0; l < locale_count; l++) names[depth][l] = text_for(section, locales[l]);
      else if (is_section) name_of_folder(folder, names, depth);
      if (inside) load_routes(inside, names, depth + 1);
      // No page there: the name is wrong, or the folder is still empty
      if (has_folder && folder.n && access(GLUE(S("src/pages/"), folder).p, F_OK)) fail("routes.config.json: there is no folder src/pages/%.*s", ARG(folder));
      if (has_folder) place_folder(folder, names, depth + is_section);
      continue;
    }
    Page *page = page_with(text_for(get(r, S("key")), S("")));
    Json *priority = get(r, S("priority"));
    if (priority) page->priority = priority->text;
    page->hidden = is(get(r, S("hidden")), "true"), page->is_listed = 1;
    for (int l = 0; l < locale_count; l++) {
      Str p = text_for(path, locales[l]);
      page->title[l] = text_for(get(r, S("title")), locales[l]);
      if (!p.n && depth) p = GLUE(S("/"), same(page->key, S("index")) ? S("") : page->key); // where its file is
      if (p.n) page->path[l] = GLUE(bases[l], p);
      if (depth) page->section[l] = names[0][l];
      if (depth == 2) page->group[l] = names[1][l];
    }
  }
}

static Str without_kind(Str file) {
  return (Str){file.p, file.n - (ends(file, S(".md")) ? 3 : ends(file, S(".html")) ? 5 : 0)};
}
static List eta_pages; // not made: they have to be .html, and not Eta
static void load_pages(Json *config) {
  read_drafts();
  List files = many_files_in("src/pages");
  Json *routes = get(config, S("routes"));
  int has_folders = find_listed(routes), has_tags = 0;
  for (size_t i = 0; i < files.count && !has_tags; i++) has_tags = find_text(files.items[i].p, files.items[i].n, "[tag]", 5) != NULL;
  if (has_folders || has_tags) load_briefs(&files);
  if (has_folders) find_sources(&files);
  load_routes(routes, (Names2){0}, 0);
  room_for_pages(page_count + files.count);
  for (size_t i = 0; i < files.count; i++) {
    // Of many pages the table is not in the cache: asked for before it is needed
    if (i + 16 < files.count) {
      Str next = without_kind(files.items[i + 16]);
      PREFETCH(&page_index[hash(next) & (index_room - 1)]);
    }
    Str key = files.items[i];
    int markdown = ends(key, S(".md")), own = -1;
    if (!markdown && !ends(key, S(".html"))) {
      if (ends(key, S(".eta"))) push(&eta_pages, key);
      if (is_shown_beside(key)) push(&beside_pages, key);
      continue;
    }
    if (!is_dev && drafts.list.count && found_in(&drafts, key) >= 0) continue;
    key.n -= markdown ? 3 : 5;
    key = without_language(key, &own);
    Page *page = page_with(key);
    if (own < 0 ? page->general : page->own[own]) {
      fail("src/pages/%.*s: there is a .md and a .html for this page", ARG(files.items[i]));
    }
    if (own < 0) page->general = 1;
    else page->own[own] = 1;
    for (int l = 0; l < locale_count; l++) {
      if (own == l || (own < 0 && !page->file[l].n)) page->file[l] = files.items[i], page->markdown[l] = markdown;
      if (page->path[l].p) continue;
      if (page->title[l].p) continue; // listed, without a path in this language
      page->path[l] = GLUE(bases[l], S("/"), same(key, S("index")) ? S("") : key);
    }
  }
  // Listed in routes.config.json, a draft would be in menus and sitemaps
  for (size_t i = 0; i < drafts.list.count && !is_dev; i++) {
    Str key = drafts.list.items[i];
    mix(&shared_stamp, hash(key)); // without this file, its page may be back
    key.n -= 3;
    int own = -1;
    key = without_language(key, &own);
    Page *page = find_page(key);
    for (int l = 0; page && l < locale_count; l++) if (!page->file[l].n) page->path[l] = (Str){0};
  }
}

static Str replace_all(Str s, Str what, Str by);
#include "tags.h"

// ---- Working out templates for a language

typedef struct {
  int locale;
  const char *file;
  Value title, body;
  Str layout;
  Tag *tag;        // the page is for it
  int lists_pages; // depends on other pages
  int depth;
  int tries, differs; // tries: what has to be the same on all pages and is not sets `differs`, and is no mistake yet
  Program *inner;  // what `raw body` is, when it is another template
  size_t barrier;
} Build;

static Node *read_template(Str path) {
  Buf b = {0};
  if (!read_into(&b, path.p, 1)) {
    Str eta = text("%.*s.eta", (int)(path.n - strlen(".html")), path.p);
    if (!access(eta.p, F_OK)) fail("there is no %s, but there is %s: rename it, and build again to see what to write in it", path.p, eta.p);
    fail("there is no %s", path.p);
  }
  TemplateIn in = {as_str(b), path.p, b.p};
  return read_nodes(&in, 0, NULL);
}
#include "docs.h"
#include "highlight.h"

static Node *template(const char *folder, Str name) { // of layouts and partials: read once
  static Names names;
  static Node **nodes;
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  Str path = GLUE(S("src/"), str(folder), S("/"), name, S(".html"));
  pthread_mutex_lock(&lock);
  int at = found_in(&names, path);
  if (at < 0) {
    add_name(&names, path);
    at = names.list.count - 1;
    nodes = realloc(nodes, names.list.count * sizeof(Node *));
    nodes[at] = read_template(path);
  }
  Node *found = nodes[at];
  pthread_mutex_unlock(&lock);
  return found;
}

static Value constant(Str s) { return (Value){.text = s}; }
static Value evaluate(Build *b, Var *vars, Str source);
static Json *feeds(void); static Str feed_path(Str folder, int l);

// Each once, with the first of the files it is in: whichever page comes first
static Names untranslated; static List untranslated_in;
static void missing_translation(int l, Str key, const char *file, int shown) {
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  Str message = text("src/data/%.*s.json has no \"%.*s\": ", ARG(locales[l]), ARG(key));
  Str in = shown ? text("%s shows the \"%.*s\" text", file, ARG(locales[default_locale])) : text("%s shows the key", file);
  pthread_mutex_lock(&lock);
  all_mistaken = 1;
  int at = found_in(&untranslated, message);
  if (at < 0) add_name(&untranslated, message), push(&untranslated_in, in);
  else if (compare(in, untranslated_in.items[at]) < 0) untranslated_in.items[at] = in;
  pthread_mutex_unlock(&lock);
}

static Value variable(Build *b, Var *vars, Str name) {
  Str rest = {0};
  const char *dot = memchr(name.p, '.', name.n);
  if (dot) rest = from(name, dot + 1 - name.p), name.n = dot - name.p;
  for (Var *v = vars; v; v = v->up) {
    if (!same(v->name, name)) continue;
    if (v->value.kind != THING && rest.n && !same(rest, S("code"))) fail("%s: %.*s is a text, and has no \"%.*s\"", b->file, ARG(name), ARG(rest));
    if (v->value.kind != THING) return v->value;
    Item *item = v->value.thing;
    if (!rest.n) fail("%s: %.*s is a page, not a text: {{ %.*s.title }} is its title", b->file, ARG(name), ARG(name));
    if (same(rest, S("title"))) return constant(item->title);
    if (same(rest, S("path"))) return constant(item->path);
    if (same(rest, S("key"))) return constant(item->key);
    return constant(field(&item->data, rest));
  }
  if (same(name, S("page"))) {
    if (same(rest, S("key"))) return (Value){.kind = F_KEY};
    if (same(rest, S("path"))) return (Value){.kind = F_PATH};
    if (same(rest, S("section"))) return (Value){.kind = F_SECTION};
    return (Value){.kind = F_DATA, .text = rest};
  }
  if (same(name, S("nav"))) {
    for (size_t i = 0; i < sizeof(NAV) / sizeof(*NAV); i++) if (same(rest, str(NAV[i]))) return (Value){.kind = F_NAV, .text = str(NAV[i])};
    fail("%s: nav has no \"%.*s\"", b->file, ARG(rest));
  }
  if (rest.n) fail("%s: there is no \"%.*s.%.*s\"", b->file, ARG(name), ARG(rest));
  if (same(name, S("toc"))) return (Value){.kind = F_TOC};
  if (same(name, S("tags"))) return need_tags(b->file), (Value){.kind = F_TAGS};
  if (same(name, S("tag"))) {
    if (!b->tag) fail("%s: {{ tag }} is only in the template of their pages, [tag].html. {{ raw tags }} are links to those of a page", b->file);
    return constant(b->tag->title);
  }
  if (same(name, S("title"))) return b->title;
  if (same(name, S("body"))) return b->body;
  if (same(name, S("locale"))) return constant(locales[b->locale]);
  if (same(name, S("default"))) return constant(locales[default_locale]);
  if (same(name, S("direction"))) {
    int l = b->locale;
    return constant(same(locales[l], S("ar")) || same(locales[l], S("he")) || same(locales[l], S("fa")) || same(locales[l], S("ur"))
                      ? S("rtl") : S("ltr"));
  }
  fail("%s: there is no \"%.*s\"", b->file, ARG(name));
  return constant(S(""));
}

static Str known(Build *b, Value v, Str what) {
  if (v.kind != CONSTANT && !b->tries) fail("%s: %.*s has to be the same on all pages", b->file, ARG(what));
  if (v.kind != CONSTANT) return b->differs = 1, S("");
  return v.text;
}
static int locale_named(Build *b, Str name) {
  for (int l = 0; l < locale_count; l++) if (same(locales[l], name)) return l;
  if (b->differs) return 0;
  fail("%s: there is no language \"%.*s\"", b->file, ARG(name));
  return 0;
}

static Str replace_all(Str s, Str what, Str by) {
  Buf b = {0};
  const char *at;
  while (s.n && (at = find_text(s.p, s.n, what.p, what.n))) {
    add(&b, (Str){s.p, at - s.p});
    add(&b, by);
    s = from(s, at + what.n - s.p);
  }
  add(&b, s);
  return as_str(b);
}

// `languages.[l]` or `?lang=[locale]`: a value that is known, inside other text
static Str expand(Build *b, Var *vars, Str s) {
  Buf out = {0};
  if (!memchr(s.p, '[', s.n)) return s;
  for (size_t i = 0; i < s.n; i++) {
    const char *close = s.p[i] == '[' ? memchr(s.p + i, ']', s.n - i) : NULL;
    Str name = {s.p + i + 1, close ? (size_t)(close - s.p) - i - 1 : 0};
    int found = same(name, S("locale"));
    for (Var *v = vars; v && !found; v = v->up) found = same(v->name, name);
    if (found) {
      add(&out, known(b, variable(b, vars, name), name));
      i += name.n + 1;
    } else {
      add_char(&out, s.p[i]);
    }
  }
  return as_str(out);
}

static Value evaluate(Build *b, Var *vars, Str source) {
  Str rest = source, verb = word(&rest);
  if (verb.n > 1 && (*verb.p == '\'' || *verb.p == '"')) return constant(expand(b, vars, (Str){verb.p + 1, verb.n - 2}));
  if (!rest.n) return variable(b, vars, verb);
  if (same(verb, S("t"))) {
    Str key = expand(b, vars, word(&rest));
    if (b->differs) return constant(key);
    Json *found = get_path(data[b->locale], key);
    if (!found) {
      found = get_path(data[default_locale], key);
      missing_translation(b->locale, key, b->file, is_text(found));
    }
    Str s = is_text(found) ? found->text : key;
    while (rest.n) {
      Str pair = word(&rest);
      const char *equals = memchr(pair.p, '=', pair.n);
      if (!equals) fail("%s: name='value' expected in {{ %.*s }}", b->file, ARG(source));
      Str value = from(pair, equals + 1 - pair.p);
      s = replace_all(s, text("{{%.*s}}", (int)(equals - pair.p), pair.p), known(b, evaluate(b, vars, value), value));
    }
    return constant(s);
  }
  if (same(verb, S("url"))) {
    Page *page = find_page(rest);
    if (!page || !page->path[b->locale].n) fail("%s: there is no page \"%.*s\"", b->file, ARG(rest));
    return constant(address(page, b->locale));
  }
  if (same(verb, S("here"))) {
    Str name = rest;
    for (Var *v = vars; v; v = v->up) if (same(v->name, rest)) name = known(b, v->value, rest);
    if (same(rest, S("default"))) name = locales[default_locale];
    return (Value){.kind = F_HERE, .locale = locale_named(b, name)};
  }
  if (same(verb, S("feed"))) {
    for (Json *f = feeds(); f; f = f->next) if (same(f->text, rest)) return constant(feed_path(rest, b->locale));
    fail("%s: site.json has no feed for \"%.*s\": \"feeds\": [\"%.*s\"]", b->file, ARG(rest), ARG(rest));
  }
  if (same(verb, S("full"))) {
    Value v = evaluate(b, vars, rest);
    if (v.kind == CONSTANT) v.text = text("%.*s%.*s", ARG(site_url), ARG(v.text));
    else v.prefix = site_url;
    return v;
  }
  if (same(verb, S("upper"))) {
    Str s = known(b, evaluate(b, vars, rest), rest);
    char *copy = zero_ended(s);
    for (size_t i = 0; i < s.n; i++) if (copy[i] >= 'a' && copy[i] <= 'z') copy[i] -= 32;
    return constant((Str){copy, s.n});
  }
  if (same(verb, S("srcset"))) {
    if (found_in(&asset_names, rest) < 0 && !b->differs) fail("%s: there is no asset %.*s", b->file, ARG(rest));
    return constant(srcset_of(rest));
  }
  if (same(verb, S("asset")) || same(verb, S("inline"))) {
    int at = found_in(&asset_names, rest);
    if (at < 0 && b->differs) return constant(S(""));
    if (at < 0) fail("%s: there is no asset %.*s", b->file, ARG(rest));
    return constant(same(verb, S("asset")) ? asset_paths.items[at] : asset_text(at));
  }
  fail("%s: {{ %.*s }} is not understood", b->file, ARG(source));
  return constant(S(""));
}

static int is_true(Str s) { return s.n && !same(s, S("false")) && !same(s, S("null")); }

static void work_out(Build *b, Program *out, Node *node, Var *vars) {
  if (++b->depth > 100) fail("%s: templates include each other", b->file);
  for (; node && !b->differs; node = node->next) {
    switch (node->type) {
      case TEXT:
        add_text(out, node->text, &b->barrier);
        break;
      case PUT: {
        Str rest = node->text, raw = word(&rest);
        int is_raw = same(raw, S("raw")) && rest.n;
        if (same(raw, S("body")) && same(word(&rest), S("with"))) { // {{ body with posts at '<!-- posts -->' }}
          Str partial = word(&rest);
          if (!same(word(&rest), S("at")) || !rest.n || b->inner) fail("%s: {{ %.*s }} is not understood", b->file, ARG(node->text));
          Program part = {0};
          size_t barrier = b->barrier;
          b->barrier = 0;
          work_out(b, &part, template("partials", partial), vars);
          b->barrier = barrier;
          if (b->tries) b->differs = 1;
          else if (part.count > 1 || (part.count && part.ops[0].type != O_TEXT)) fail("%s: %.*s has to be the same on all pages", b->file, ARG(partial));
          Value body = b->body;
          body.text = evaluate(b, vars, rest).text; // where
          body.prefix = part.count ? part.ops[0].a.text : S(""); // what
          add_op(out, (Op){.type = O_RAW, .a = body});
          break;
        }
        Value v = evaluate(b, vars, is_raw ? rest : node->text);
        if (v.kind == F_BODY && b->inner) { // the other template goes here
          size_t shift = out->count;
          for (size_t i = 0; i < b->inner->count; i++) {
            Op op = b->inner->ops[i];
            op.to += shift;
            add_op(out, op);
          }
          b->barrier = out->count;
        } else if (v.kind == CONSTANT) {
          Buf escaped = {0};
          if (!is_raw) add_escaped(&escaped, v.text);
          add_text(out, is_raw ? v.text : as_str(escaped), &b->barrier);
        } else {
          add_op(out, (Op){.type = is_raw ? O_RAW : O_PUT, .a = v});
        }
        break;
      }
      case IF: {
        Str a = node->text, with = {0};
        int differs = 0;
        const char *sign = find_text(a.p, a.n, " == ", 4);
        if (!sign && (sign = find_text(a.p, a.n, " != ", 4))) differs = 1;
        if (sign) with = trim(from(a, sign + 4 - a.p)), a = trim((Str){a.p, sign - a.p});
        Value x = evaluate(b, vars, a), y = with.n ? evaluate(b, vars, with) : (Value){0};
        if (x.kind == CONSTANT && y.kind == CONSTANT) {
          int yes = with.n ? same(x.text, y.text) != differs : is_true(x.text);
          work_out(b, out, yes ? node->then : node->otherwise, vars);
          break;
        }
        if (b->tries && (x.kind == F_TITLE || y.kind == F_TITLE)) { // a branch that no page takes may have mistakes
          b->differs = 1;
          break;
        }
        size_t unless = out->count;
        add_op(out, (Op){.type = O_UNLESS, .a = x, .b = y, .differs = with.n ? differs : 2});
        b->barrier = out->count;
        work_out(b, out, node->then, vars);
        if (node->otherwise) {
          size_t jump = out->count;
          add_op(out, (Op){.type = O_JUMP});
          out->ops[unless].to = b->barrier = out->count;
          work_out(b, out, node->otherwise, vars);
          out->ops[jump].to = b->barrier = out->count;
        } else {
          out->ops[unless].to = b->barrier = out->count;
        }
        break;
      }
      case EACH: {
        Str rest = node->text, what = word(&rest);
        if (same(what, S("languages"))) {
          for (int l = 0; l < locale_count; l++) {
            Var var = {node->name, constant(locales[l]), vars};
            work_out(b, out, node->then, &var);
          }
        } else if (same(what, S("tabs"))) { // each section, and each page that is in none
          Str last = {0};
          for (size_t i = 0; i < page_count; i++) {
            Page *page = &pages[i];
            Str section = page->section[b->locale];
            if (page->hidden || !page->path[b->locale].n || (section.n && same(section, last))) continue;
            last = section;
            Item *item = alloc(sizeof(Item));
            *item = (Item){.title = section.n ? section : page->title[b->locale], .path = address(page, b->locale), .key = page->key};
            Var var = {node->name, {.kind = THING, .thing = item}, vars};
            work_out(b, out, node->then, &var);
          }
        } else if (same(what, S("menu"))) {
          Str group = {0};
          for (size_t i = 0; i < page_count; i++) {
            Page *page = &pages[i];
            if (page->hidden || !page->path[b->locale].n) continue;
            Item *item = alloc(sizeof(Item));
            *item = (Item){.title = page->title[b->locale], .path = address(page, b->locale), .key = page->key};
            add_field(&item->data, S("section"), page->section[b->locale]), add_field(&item->data, S("group"), page->group[b->locale]);
            // The group, at the first page in it
            add_field(&item->data, S("starts"), same(page->group[b->locale], group) ? S("") : page->group[b->locale]);
            group = page->group[b->locale];
            Var var = {node->name, {.kind = THING, .thing = item}, vars};
            work_out(b, out, node->then, &var);
          }
        } else if (same(what, S("pages")) || same(what, S("tags")) || same(what, S("tagged")) || ends(what, S(".tags"))) {
          Items list = {0};
          if (!same(what, S("pages"))) need_tags(b->file);
          if (same(what, S("pages"))) list = pages_in(rest, b->locale);
          else if (same(what, S("tags"))) list = all_tags(b->locale);
          else if (same(what, S("tagged"))) list = tagged_pages(b->locale, known(b, evaluate(b, vars, rest), rest));
          else if (same(what, S("page.tags"))) fail("%s: the tags of a page are {{ raw tags }}, which is links to them", b->file);
          else list = tags_in(known(b, variable(b, vars, what), what), b->locale);
          b->lists_pages = 1;
          for (size_t i = 0; i < list.count; i++) {
            Var var = {node->name, {.kind = THING, .thing = &list.items[i]}, vars};
            work_out(b, out, node->then, &var);
          }
        } else {
          fail("%s: {{ each }} goes through languages, menu, tabs, pages, tags or tagged, not \"%.*s\"", b->file, ARG(what));
        }
        break;
      }
      case INCLUDE:
        work_out(b, out, template("partials", node->text), vars);
        break;
      case LAYOUT:
        b->layout = node->text;
        break;
      case TITLE_IS:
        b->title = evaluate(b, vars, node->text);
        break;
    }
  }
  b->depth--;
}

// A template of pages in this language, inside its layouts
typedef struct { Str name; int locale, lists_pages, tried, for_templates, has_toc; Program program; struct Plan *plan; } Worked;
static struct Plan *make_plan(Program *program, int l, Str source);
static Program with_layouts(Str layout, int l, Program *inner, Value title, int *lists_pages, int depth, int *tries) {
  Program program = {0};
  Build b = {.locale = l, .title = title, .body = {.kind = F_BODY}, .inner = inner, .tries = tries != NULL};
  b.file = text("src/layouts/%.*s.html", ARG(layout)).p;
  work_out(&b, &program, template("layouts", layout), NULL);
  *lists_pages |= b.lists_pages;
  if (tries) *tries |= b.differs;
  if (!b.layout.n) return program;
  if (depth > 20) fail("%s: layouts are inside each other", b.file);
  Program inside = program;
  program = with_layouts(b.layout, l, &inside, b.title, lists_pages, depth + 1, tries);
  return program;
}

static Worked **layouts;
static size_t layout_count;
static pthread_mutex_t layout_lock = PTHREAD_MUTEX_INITIALIZER;
// For Markdown; or, the same for all templates that are in it, when it can be:
// nothing that is worked out may depend on the title, nor look at the body
static int fits_templates(Program *program) {
  for (size_t i = 0; i < program->count; i++) {
    Op *op = &program->ops[i];
    if (op->b.kind == F_BODY || (op->a.kind == F_BODY && (op->type != O_RAW || op->a.text.n || op->a.prefix.n))) return 0;
  }
  return 1;
}
static Worked *layout_for(Str name, int l, int for_templates) {
  pthread_mutex_lock(&layout_lock);
  Worked *found = NULL;
  for (size_t i = 0; i < layout_count && !found; i++) {
    if (layouts[i]->locale == l && layouts[i]->tried == for_templates && same(layouts[i]->name, name)) found = layouts[i];
  }
  if (!found) {
    found = alloc(sizeof(Worked));
    *found = (Worked){.name = text("%.*s", ARG(name)), .locale = l, .tried = for_templates};
    int differs = 0;
    found->program = with_layouts(found->name, l, NULL, (Value){.kind = F_TITLE}, &found->lists_pages, 1, for_templates ? &differs : NULL);
    if (for_templates) found->for_templates = !differs && fits_templates(&found->program);
    else found->plan = make_plan(&found->program, l, text("src/layouts/%.*s.html", ARG(name)));
    for (size_t i = 0; i < found->program.count; i++) found->has_toc |= found->program.ops[i].a.kind == F_TOC || found->program.ops[i].b.kind == F_TOC;
    layouts = realloc(layouts, (layout_count + 1) * sizeof(*layouts));
    layouts[layout_count++] = found;
  }
  pthread_mutex_unlock(&layout_lock);
  return found;
}

// ---- Making a page

// What a page's Markdown became
typedef struct {
  Buf html;       // minified
  int is_ready;   // can be put in a Plan
  struct Link { size_t at, size; int is_href; } *links;
  size_t count, room;
  Buf plain;      // as the converter wrote it
  Buf other;      // for change_code() and change_images()
  Str key;        // of the page
  Shift *shifts;
  size_t shift_count, shift_room;
  int has_plain;
} Text;

typedef struct { Str path; int files, is_untouched; } OutputFolder;
typedef struct { size_t from, to; Str id, written; int is_there; } Anchor; // a link to a heading, from a page to a page: places in `outputs`
typedef struct {
  Buf source, noted, html, small, title, body, toc;
  Text text;
  List links; // to check: the path, the link as written, the page that has it
  Fields fields;
  Markdown *markdown;
  Worked *layout[LOCALES], *outer[LOCALES]; // the last one; and of a template
  int made, same, planned, makes_extras;
  Anchor *anchors;
  size_t anchor_count, anchor_room;
  OutputFolder outputs[LOCALES]; // the last one
  int touched; // how many pages are in folders that changed
} Worker;
typedef struct { Page *page; int l; Str title, body, toc; Fields *fields; } Now;

static void put(Buf *out, Value *v, Now *now, int raw) {
  Str s = v->text;
  if (v->kind == F_BODY && s.n) {
    Str body = now->body;
    const char *at = find_text(body.p, body.n, s.p, s.n);
    add(out, at ? (Str){body.p, at - body.p} : body);
    if (at) add(out, v->prefix), add(out, from(body, at + s.n - body.p));
    return;
  }
  switch (v->kind) {
    case F_TITLE: s = now->title; break;
    case F_BODY: s = now->body; break;
    case F_KEY: s = now->page->key; break;
    case F_PATH: s = address(now->page, now->l); break;
    case F_HERE: s = address(now->page, v->locale); break;
    case F_TOC: s = now->toc; break;
    case F_TAGS: s = tag_links(now->fields, now->l); break;
    case F_NAV: s = nav_value(v->text, now->page, now->l); break;
    case F_DATA: s = field(now->fields, v->text); break;
    case F_SECTION: {
      s = now->page->key;
      const char *slash = memchr(s.p, '/', s.n);
      if (slash) s.n = slash - s.p;
      break;
    }
    default: break;
  }
  if (raw) add(out, v->prefix), add(out, s);
  else add_escaped(out, v->prefix), add_escaped(out, s);
}

static void run(Program *program, Now *now, Buf *out) {
  static PER_THREAD Buf x, y;
  for (size_t i = 0; i < program->count; i++) {
    Op *op = &program->ops[i];
    switch (op->type) {
      case O_TEXT: add(out, op->a.text); break;
      case O_PUT: put(out, &op->a, now, 0); break;
      case O_RAW: put(out, &op->a, now, 1); break;
      case O_JUMP: i = op->to - 1; break;
      case O_UNLESS:
        x.n = y.n = 0;
        put(&x, &op->a, now, 1);
        put(&y, &op->b, now, 1);
        if (!(op->differs == 2 ? is_true(as_str(x)) : same(as_str(x), as_str(y)) != op->differs)) i = op->to - 1;
        break;
    }
  }
}

// `a/b/../c` => `a/c`, without a slash first
static Str joined(Str folder, Str path) {
  Str parts[64];
  int n = 0;
  Str both = GLUE(folder, S("/"), path);
  int slash = ends(both, S("/")) || ends(both, S("/.")) || ends(both, S("/.."));
  while (both.n) {
    const char *end = memchr(both.p, '/', both.n);
    Str part = {both.p, end ? (size_t)(end - both.p) : both.n};
    both = from(both, part.n + (end != NULL));
    if (!part.n || same(part, S("."))) continue;
    if (same(part, S(".."))) { n -= n > 0; continue; }
    if (n < 64) parts[n++] = part;
  }
  Buf b = {0};
  for (int i = 0; i < n; i++) {
    if (i) add_char(&b, '/');
    add(&b, parts[i]);
  }
  if (slash && n) add_char(&b, '/');
  return as_str(b);
}

// The file name that a URL path stands for: `my%20file.pdf` is "my file.pdf"
static Str decoded(Str path) {
  Buf b = {0};
  path = replace_all(path, S("&amp;"), S("&"));
  for (size_t i = 0; i < path.n; i++) {
    unsigned code;
    if (path.p[i] == '%' && i + 2 < path.n && sscanf((char[]){path.p[i + 1], path.p[i + 2], 0}, "%2x", &code) == 1) {
      add_char(&b, code), i += 2;
    } else {
      add_char(&b, path.p[i]);
    }
  }
  return as_str(b);
}

// A page's path, where HTML or XML has an address: pages may be named as people do
static void add_path(Buf *out, Str path) {
  for (size_t i = 0; i < path.n; i++) {
    char c = path.p[i];
    if (c == '&') add(out, S("&amp;"));
    else if (strchr(" \"<>%?#", c)) add(out, text("%%%02X", c));
    else add_char(out, c);
  }
}

// A link as rewriteLinksWithRoutes() in locale-utils.js makes it
static void put_link(Buf *out, Str link, Page *page, int l, int is_href) {
  Str base = bases[l];
  if (ends(base, S("/"))) base.n--;
  size_t n = 0;
  if (link.n && letter(*link.p)) {
    while (n < link.n && (letter(link.p[n]) || (link.p[n] >= '0' && link.p[n] <= '9') || strchr("+.-", link.p[n]))) n++;
  }
  int final = !link.n || (n && n < link.n && link.p[n] == ':') || strchr("#?", *link.p) || starts(link, S("//")) ||
              starts(link, S("/assets/"));
  for (int i = 0; i < locale_count && !final; i++) {
    final = bases[i].n && starts(link, bases[i]) && (link.n == bases[i].n || link.p[bases[i].n] == '/');
  }
  if (!final && *link.p == '/') {
    size_t end = 0;
    while (end < link.n && !strchr("?#", link.p[end])) end++;
    Str file = from(decoded((Str){link.p, end}), 1);
    final = public_files.count && bsearch(&file, public_files.items, public_files.count, sizeof(Str), by_text) != NULL;
  }
  if (starts(link, S("/assets/"))) { // in Markdown, which has no {{ asset }}
    size_t end = 0;
    while (end < link.n && !strchr("?#", link.p[end])) end++;
    int at = found_in(&asset_names, decoded((Str){link.p, end}));
    if (at >= 0) { add_path(out, asset_paths.items[at]), add(out, from(link, end)); return; }
  }
  if (final) { add(out, link); return; }
  size_t end = 0;
  while (end < link.n && !strchr("?#", link.p[end])) end++;
  Str folder = page->key, path = {link.p, end}, key = path;
  while (folder.n && folder.p[folder.n - 1] != '/') folder.n--;
  if (is_href) {
    if (starts(key, S("/"))) key = from(key, 1);
    if (ends(key, S(".html"))) key.n -= 5;
    Page *to = *link.p == '/' ? NULL : find_page(joined(folder, key));
    if (!to || !to->path[l].n) to = find_page(key);
    if (to && to->path[l].n) {
      add(out, to->path[l]);
      add(out, from(link, end));
      return;
    }
    Str name = decoded(key); // "my%20page" is "my page.md", and so is "my%20page/"
    if (ends(name, S("/"))) name.n--;
    to = same(name, key) ? NULL : find_page(joined(*link.p == '/' ? S("") : folder, name));
    if (to && to->path[l].n) {
      add_path(out, to->path[l]);
      add(out, from(link, end));
      return;
    }
  }
  if (beside_pages.count) {
    int at = found_in(&asset_names, GLUE(S("/pages/"), joined(*link.p == '/' ? S("") : folder, decoded(path))));
    if (at >= 0) { add_path(out, asset_paths.items[at]), add(out, from(link, end)); return; }
  }
  add(out, base);
  add_char(out, '/');
  if (*link.p == '/') {
    while (link.n && *link.p == '/') link = from(link, 1);
    add(out, link);
    return;
  }
  Str whole = joined(folder, path);
  for (size_t i = 0; i < whole.n; i++) {
    unsigned char c = whole.p[i];
    if (c >= 0x80 || c == ' ' || c == '`' || c == '{' || c == '}' || c == '^') add(out, text("%%%02X", c));
    else add_char(out, c);
  }
  add(out, from(link, end));
}

// Pages by path: open addressing, as page_index
static int *path_index;
static size_t path_room;
static size_t place_of_path(Str path) {
  uint64_t h = hash(path);
  for (size_t i = h & (path_room - 1);; i = (i + 1) & (path_room - 1)) {
    if (!path_index[i] || same(pages[(path_index[i] - 1) / LOCALES].path[(path_index[i] - 1) % LOCALES], path)) return i;
  }
}
static void index_paths(void) {
  for (path_room = 64; path_room < page_count * locale_count * 2;) path_room *= 2;
  path_index = alloc(path_room * sizeof(int));
  for (size_t i = 0; i < page_count; i++) {
    for (int l = 0; l < locale_count; l++) {
      if (i + 16 < page_count) PREFETCH(&path_index[hash(pages[i + 16].path[l]) & (path_room - 1)]);
      if (pages[i].file[l].n && pages[i].path[l].n) path_index[place_of_path(pages[i].path[l])] = i * LOCALES + l + 1;
    }
  }
}
// 0: no page has that path, else its place * LOCALES + the language + 1. Only what
// makes a page asks: for an unchanged site there is no index
static int page_at(Str path) {
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  static int is_made;
  if (!LATEST(is_made)) {
    pthread_mutex_lock(&lock);
    if (!is_made) {
      index_paths();
      SHARE(is_made, 1);
    }
    pthread_mutex_unlock(&lock);
  }
  return path_index[place_of_path(path)];
}

static void add_anchor(Worker *w, size_t to, Str id, Str written);
static void check_link(Worker *w, Str url, Str link, Str source) { // source: the file it is in
  if (url.n && *url.p == '#') add_anchor(w, making - 1, from(url, 1), link);
  if (!url.n || *url.p != '/' || (url.n > 1 && url.p[1] == '/')) return; // another site, or this page
  size_t n = 0;
  while (n < url.n && url.p[n] != '?' && url.p[n] != '#') n++;
  const char *anchor = memchr(url.p + n, '#', url.n - n);
  Str id = anchor ? from(url, anchor + 1 - url.p) : S("");
  url.n = n;
  int to = page_at(memchr(url.p, '%', n) || memchr(url.p, '&', n) ? decoded(url) : url);
  if (to && id.n) add_anchor(w, (size_t)(to - 1) / LOCALES * locale_count + (to - 1) % LOCALES, id, link);
  if (to) return;
  // Not a page: looked at once all is made
  for (size_t i = w->links.count; i >= 4 && i + 128 > w->links.count && w->links.items[i - 1].n == making; i -= 4) if (same(w->links.items[i - 4], url) && same(w->links.items[i - 2], source)) return;
  push(&w->links, (Str){zero_ended(url), url.n});
  push(&w->links, (Str){zero_ended(link), link.n});
  push(&w->links, source);
  push(&w->links, (Str){NULL, making});
}

static void put_url(Worker *w, Buf *out, Str link, Page *page, int l, int is_href) {
  size_t at = out->n;
  put_link(out, link, page, l, is_href);
  check_link(w, (Str){out->p + at, out->n - at}, link, page->file[l]);
}

// From left to right, as with a plan: a link is not read again as another
static void rewrite(Worker *w, Page *page, int l) {
  Buf *html = &w->html, *to = &w->small;
  const char *p = html->p, *end = p + html->n, *href = p, *src = p; // where the next ones start
  to->n = 0;
  for (;;) {
    if (href && href - 6 < p) href = (href = p < end ? find_text(p, end - p, "href=\"", 6) : NULL) ? href + 6 : NULL;
    if (src && src - 5 < p) src = (src = p < end ? find_text(p, end - p, "src=\"", 5) : NULL) ? src + 5 : NULL;
    const char *at = href && (!src || href < src) ? href : src;
    if (!at) break;
    add(to, (Str){p, at - p});
    const char *close = memchr(at, '"', end - at);
    p = at;
    if (!close) break;
    put_url(w, to, (Str){at, close - at}, page, l, at == href);
    p = close;
  }
  add(to, (Str){p, end - p});
  Buf swap = *html;
  *html = *to;
  *to = swap;
}

// While pages are made there is no STATE: if the build stops half way, the next
// one makes them all. It has to know what was made, to delete what goes: that is
// in UNFINISHED then.
static void drop_state(void), make_extras(void), find_linked(Str output, Str html);
#include "sizes.h"
#include "plan.h"
static void read_page(Worker *w, Page *page, int l) {
  const char *input = GLUE(S("src/pages/"), page->file[l]).p;
  Look look;
  w->source.n = 0;
  if (!read_and_look(&w->source, input, MD_SLACK, &look)) fail("%s is gone", input);
  look_at_source(page - pages, l, &look);
  unix_lines(&w->source);
}

// Whether all files in a folder of dist/ are as the build that wrote STATE left them,
// without looking at each: a folder changes when one is made, moved or deleted in
// it. Two seconds, as some file systems only know those.
enum { MANY = 256 }; // pages. For fewer it takes as long to look
static int is_as_left(const char *folder) {
  struct stat s;
  if (stat(folder, &s)) return 0;
  return s.st_ctim.tv_sec * 1000000000LL + s.st_ctim.tv_nsec < started_before_this - 2000000000LL;
}
static int is_there_still(Worker *w, int l, Str output) {
  const char *slash = memrchr(output.p, '/', output.n);
  size_t n = slash - output.p;
  OutputFolder *folder = &w->outputs[l];
  if (folder->path.n != n || memcmp(folder->path.p, output.p, n)) *folder = (OutputFolder){.path = {output.p, n}};
  // Many folders with one file in each: then a file takes less
  if (++folder->files < 4) return 0;
  if (folder->files == 4) {
    char *path = zero_ended(folder->path);
    folder->is_untouched = is_as_left(path);
    for (char *p = path + n; folder->is_untouched && p > path; p--) if (*p == '/') *p = 0, folder->is_untouched = is_as_left(path);
  }
  w->touched += !folder->is_untouched;
  return folder->is_untouched;
}
static void make_page(Worker *w, Page *page) {
  Str read = {0}, parsed = {0}, source = {0}, template = {0};
  Node *nodes = NULL;
  uint64_t front = 0;
  for (int l = 0; l < locale_count; l++) {
    if (!page->file[l].n || !page->path[l].n) continue;
    size_t at = (page - pages) * locale_count + l;
    Str output = outputs[at];
    int64_t newest = language_time[l] > shared_time ? language_time[l] : shared_time;
    if (page->lists[l] && newest_page > newest) newest = newest_page;
    int must = remake || remake_language[l] || mistaken_before[at];
    making = at + 1;
    if (must && page->markdown[l] && !same(read, page->file[l])) read = page->file[l], read_page(w, page, l); // and looks at it
    int is_known = !must && stamps_before[at] && as_before(S("src/pages/"), page->file[l]);
    Look look = is_known ? (Look){.stamp = stamps_before[at]} : look_at_source(page - pages, l, NULL);
    stamps[at] = look.stamp, front_stamps[at] = fronts_before[at];
    if (look.time > newest) newest = look.time;
    if (!must && stamps[at] == stamps_before[at] && !(page->lists[l] && listed_changed) &&
        (is_known || (newest < started_before_this && is_there_still(w, l, output)) || modified(output.p) > newest)) { // at the same instant: it may be older
      // Newer than the page that changed, or the next build would make it
      if (page->lists[l] && some_same_front) utimensat(AT_FDCWD, output.p, NULL, 0);
      w->same++;
      continue;
    }
    if (!w->made) drop_state();
    w->made++, made_now[at] = 1;
    Now now = {.page = page, .l = l, .fields = &w->fields};
    Program *program, own = {0};
    Plan *plan = NULL;
    if (page->markdown[l]) {
      // Languages mostly share the text: it is parsed once
      if (!same(parsed, page->file[l])) {
        if (!same(read, page->file[l])) read = page->file[l], read_page(w, page, l);
        parsed = read;
        source = as_str(w->source);
        Str fields = {source.p, read_fields(source, &w->fields, read)};
        source = from(source, fields.n);
        front = front_stamp(fields, title_of(&w->fields, source, page->key));
        source = with_notes(source, &w->noted);
        if (source.n && source.p[source.n - 1] != '\n') ((char *)source.p)[source.n++] = '\n';
        if (!is_draft(&w->fields)) convert(w, source, page->key);
        else if (add_draft(read, stamps[at]), is_dev) convert(w, source, page->key);
      }
      if (!is_dev && is_draft(&w->fields)) continue; // all of it is made again, without this one
      front_stamps[at] = front;
      now.title = title_of(&w->fields, source, page->key);
      Str layout = field(&w->fields, S("layout"));
      if (!layout.n) layout = default_layout;
      Worked *worked = w->layout[l];
      if (!worked || !same(worked->name, layout)) worked = w->layout[l] = layout_for(layout, l, 0);
      program = &worked->program;
      plan = worked->plan;
      page->lists[l] = worked->lists_pages;
      if (worked->has_toc || makes_search) {
        Str body = w->text.is_ready ? as_str(w->text.html) : plain_html(w, source);
        if (worked->has_toc) make_toc(body, &w->toc), now.toc = as_str(w->toc);
        if (makes_search) make_search_line(page, l, now.title, body);
      }
    } else {
      const char *input = GLUE(S("src/pages/"), page->file[l]).p;
      Build b = {.locale = l, .file = input, .title = constant(page->key), .body = constant(S("")), .tag = tag_of(page, l)};
      if (b.tag) b.title = constant(b.tag->title);
      if (!same(template, page->file[l])) nodes = read_template(str(input)), template = page->file[l];
      work_out(&b, &own, nodes, NULL);
      int lists = b.lists_pages | (b.tag != NULL);
      w->fields.count = 0;
      program = &own;
      Worked *outer = b.layout.n ? w->outer[l] : NULL;
      if (b.layout.n && (!outer || !same(outer->name, b.layout))) outer = w->outer[l] = layout_for(b.layout, l, 1);
      if (outer && outer->for_templates) {
        w->title.n = w->body.n = 0;
        put(&w->title, &b.title, &now, 1), run(&own, &now, &w->body);
        now.title = as_str(w->title), now.body = as_str(w->body);
        program = &outer->program;
        lists |= outer->lists_pages;
      } else if (outer) own = with_layouts(b.layout, l, &(Program){own.ops, own.count, own.room}, b.title, &lists, 1, NULL);
      page->lists[l] = lists;
    }
    int ready = plan && follow(plan, w, &now);
#ifdef CHECK_PLANS // both ways
    Str planned = ready ? GLUE(as_str(w->small)) : S("");
    {
#else
    if (!ready) {
#endif
      if (page->markdown[l]) now.body = plain_html(w, source);
      w->html.n = 0;
      run(program, &now, &w->html);
      if (rewrite_links) rewrite(w, page, l);
      w->small.n = 0;
      reserve(&w->small, w->html.n + 1);
      w->small.n = minify_html(as_str(w->html), w->small.p);
    }
#ifdef CHECK_PLANS
    if (ready && !same(planned, as_str(w->small))) fail("%s: the plan gives\n%.*s\ninstead of\n%.*s", output.p, ARG(planned), ARG(as_str(w->small)));
    if (ready) w->planned++;
#endif
    write_file(output.p, as_str(w->small));
    find_linked(output, as_str(w->small));
  }
}

// Each thread has its own part of the pages, and then helps with the others: the
// system makes one file at a time in a folder, so side by side they would wait
static struct { _Alignas(64) int next; } parts[THREADS];
static int part_count;
static Worker workers[THREADS];
// The others start when there is work for them: each takes some 80 us, in which one
// thread looks at many pages, or makes one or two
static pthread_t helpers[THREADS];
static int has_helpers;
static void *work(void *);
static void start_helpers(void) {
  has_helpers = 1;
  for (int i = 1; i < part_count; i++) if (pthread_create(&helpers[i], NULL, work, &workers[i])) fail("cannot start a thread");
}
#ifdef SYS_unshare
// Else all threads share one table of open files, and wait for each other at its lock
static void own_files(void) { syscall(SYS_unshare, 0x400); } // CLONE_FILES
#else
static void own_files(void) {}
#endif
static void *work(void *arg) {
  Worker *w = arg;
  if (w != workers) own_files(); // the main one has the connections of `dev`
  near.is_on = 1;
  w->markdown = md_new();
  if (w->makes_extras) make_extras();
  size_t pieces = (page_count + AT_A_TIME - 1) / AT_A_TIME;
  for (int k = 0; k < part_count; k++) {
    size_t part = (w - workers + k) % part_count, end = pieces * (part + 1) / part_count;
    for (size_t at; (at = pieces * part / part_count + NEXT(parts[part].next)) < end;) {
      for (size_t i = at * AT_A_TIME; i < (at + 1) * AT_A_TIME && i < page_count; i++) {
        make_page(w, &pages[i]);
        if (w == workers && w->made > 4 && !has_helpers) start_helpers();
      }
    }
  }
  leave_folders();
  return NULL;
}

// ---- The site

static void mix(uint64_t *all, uint64_t stamp) { *all = (*all ^ stamp) * 1099511628211u; *all ^= *all >> 29; }

static void shared(const char *path) { // with its name: another may take its place
  mix(&shared_stamp, hash(str(path)) ^ stamp_of(path, &shared_time));
}
static void shared_folder(const char *folder) {
  List list = files_in(folder);
  for (size_t i = 0; i < list.count; i++) shared(GLUE(str(folder), S("/"), list.items[i]).p);
}
static List asset_files; static Look *asset_looks, *beside_looks;
static void shared_beside_pages(void) {
  beside_looks = look_at_all(S("src/pages/"), &beside_pages);
  for (size_t i = 0; i < beside_pages.count; i++) {
    mix(&shared_stamp, hash(beside_pages.items[i]) ^ beside_looks[i].stamp);
    if (beside_looks[i].time > shared_time) shared_time = beside_looks[i].time;
  }
}
static void shared_assets(void) { // images and the like; stylesheets, scripts and Markdown also for asset_stamp
  asset_files = files_in("src/assets"), asset_looks = look_at_all(S("src/assets/"), &asset_files);
  for (size_t i = 0; i < asset_files.count; i++) {
    Str name = asset_files.items[i];
    Look look = asset_looks[i];
    uint64_t stamp = hash(name) ^ look.stamp;
    mix(&shared_stamp, stamp);
    if (look.time > shared_time) shared_time = look.time;
    if (starts(name, S("images/")) && !ends(name, S(".css"))) continue;
    mix(&asset_stamp, stamp);
    if (look.time > asset_time) asset_time = look.time;
  }
}
static uint64_t shared_program_stamp;
static void shared_program(void) { // another one may make other pages
  char path[4096] = "/proc/self/exe";
#ifdef __APPLE__
  _NSGetExecutablePath(path, &(uint32_t){sizeof(path)});
#endif
  shared(path);
  shared_program_stamp = stamp_of(path, &asset_time);
}

#include "extras.h"
static void drop_state(void) { rename(STATE, UNFINISHED); }

#include "pictures.h"
#include "linked.h"
#include "anchors.h"
#include "checks.h"
static int read_beside(Buf *b, Str path) {
  for (size_t i = 0; i < picture_count; i++) {
    Picture *p = &pictures[i];
    for (int k = 0; k < VERSIONS; k++) if (same(version_of(p, k), path)) return read_picture(p, k, b), 1;
  }
  return 0;
}

// Without reading it into memory, when the system can: videos are large
static void copy_file(const char *source, const char *copy) {
  int in = open(source, O_RDONLY);
  struct stat s;
  if (in < 0 || fstat(in, &s)) fail("%s: %s", source, strerror(errno));
  int out = open_to_write(copy);
  off_t size = 0;
#if defined(__linux__) && !defined(__TINYC__)
  for (ssize_t n; (n = copy_file_range(in, NULL, out, NULL, 1 << 30, 0)) > 0;) size += n;
#endif
  static PER_THREAD char buffer[1 << 16]; // the rest, or all of it where it cannot
  for (ssize_t n; (n = read(in, buffer, sizeof(buffer)));) {
    if (n < 0) fail("%s: %s", source, strerror(errno));
    for (ssize_t at = 0, some; at < n; at += some, size += some) {
      if ((some = write(out, buffer + at, n - at)) < 0) fail("%s: %s", copy, strerror(errno));
    }
  }
  if (!fstat(out, &s) && s.st_size > size && ftruncate(out, size)) fail("%s: %s", copy, strerror(errno));
  close(in), close(out);
}

static void copy_one(void *own_manifest, size_t i) {
  Str name = public_files.items[i];
  if (find_text(name.p, name.n, "site.webmanifest", 16) && *(int *)own_manifest) return;
  if (!make_all && public_before[i] && as_before(S("public/"), name)) {
    public_stamps[i] = public_before[i];
    return;
  }
  const char *source = GLUE(S("public/"), name).p, *copy = GLUE(S("dist/"), name).p;
  Look look = look_at(source);
  public_stamps[i] = look.stamp;
  if (!make_all && look.stamp == public_before[i] && modified(copy) >= look.time) return;
  copy_file(source, copy);
  (void)SET_ONCE(state_changed);
}
static void copy_public(void) {
  int own_manifest = wanted("webManifest", 1);
  in_parallel(public_files.count, 32, copy_one, &own_manifest);
}

// Files with their hash in the name
static void copy_assets(const char *folder, const char *to) {
  List list = files_in(text("src/assets/%s", folder).p);
  for (size_t i = 0; i < list.count; i++) {
    Str name = list.items[i], file = name;
    const char *slash = memrchr(name.p, '/', name.n), *dot = memrchr(name.p, '.', name.n);
    if (!dot || (slash && slash > dot)) continue;
    Buf b = {0};
    read_into(&b, text("src/assets/%s/%.*s", folder, ARG(name)).p, 0);
    if (same((Str){dot, name.p + name.n - dot}, S(".js"))) {
      Str small = minify_js(as_str(b));
      b = (Buf){(char *)small.p, small.n, 0};
    }
    Str extension = {dot, name.p + name.n - dot};
    Str path = text("/assets/%s/%.*s.%.*s%.*s", to, (int)(dot - file.p), file.p, ARG(short_hash(as_str(b))), ARG(extension));
    add_asset(text("/assets/%s/%.*s", to, ARG(file)), as_str(b), path);
    const char *output = text("dist%.*s", ARG(path)).p;
    if (make_all || !modified(output)) write_file(output, as_str(b));
  }
}

// A stylesheet after those it imports, each once
static void add_css(Buf *out, List *seen, Str path) {
  for (size_t i = 0; i < seen->count; i++) if (same(seen->items[i], path)) return;
  push(seen, path);
  if (!starts(path, S("src/assets/"))) asset_stamp = 0; // who knows when that changes
  Buf b = {0}, own = {0};
  if (!read_into(&b, zero_ended(path), 0)) return;
  Str css = as_str(b), folder = path;
  while (folder.n && folder.p[folder.n - 1] != '/') folder.n--;
  const char *at;
  while (css.n && (at = find_text(css.p, css.n, "@import", 7))) {
    Str rest = from(css, at + 7 - css.p);
    size_t i = 0;
    while (i < rest.n && blank(rest.p[i])) i++;
    int url = i && starts(from(rest, i), S("url("));
    if (url) i += 4;
    const char *close = i && i < rest.n && (rest.p[i] == '"' || rest.p[i] == '\'') ? rest.p + i + 1 : NULL;
    while (close && close < rest.p + rest.n && *close != '"' && *close != '\'' && *close != '\n') close++;
    if (!close || close == rest.p + rest.n || *close == '\n') { // something else
      add(&own, (Str){css.p, rest.p - css.p});
      css = rest;
      continue;
    }
    Str name = {rest.p + i + 1, close - rest.p - i - 1};
    add(&own, (Str){css.p, at - css.p});
    css = from(rest, close + 1 - rest.p);
    if (url && starts(css, S(")"))) css = from(css, 1);
    if (starts(css, S(";"))) css = from(css, 1);
    if (!starts(name, S("http")) && !starts(name, S("/"))) add_css(out, seen, joined(folder, name));
  }
  add(&own, css);
  add_char(&own, '\n');
  add(out, as_str(own));
}

static void make_css(void) {
  List list = files_in("src/assets/css");
  for (size_t i = 0; i < list.count; i++) {
    Str name = list.items[i];
    if (!ends(name, S(".css"))) continue;
    Buf b = {0};
    List seen = {0};
    add_css(&b, &seen, text("src/assets/css/%.*s", ARG(name)));
    Str css = minify_css(as_str(b));
    Str path = text("/assets/styles/%.*s.%.*s.css", (int)name.n - 4, name.p, ARG(short_hash(css)));
    add_asset(text("/assets/styles/%.*s", ARG(name)), css, path);
    const char *output = text("dist%.*s", ARG(path)).p;
    if (make_all || !modified(output)) write_file(output, css);
  }
}


// Stylesheets, scripts and Markdown are only read when one of them changed: ASSETS
// has their stamp, and then a line for each, with its name and its path. An
// empty line comes between those before the images and those after them.
#define ASSETS ".plumelet/assets"

static Str old_assets, known_assets; // known: what is still right in it

static void find_assets(void) {
  Buf old = {0};
  read_into(&old, ASSETS, 0);
  Str rest = old_assets = as_str(old);
  if (!rest.n || !asset_stamp || make_all || modified(ASSETS) <= asset_time) return;
  Str first = next_line(&rest);
  known_assets = rest;
  int right = take_stamp(&first) == asset_stamp;
  List paths = {0};
  while (right && rest.n) {
    Str line = next_line(&rest);
    const char *tab = memchr(line.p, '\t', line.n);
    if (tab) push(&paths, from(line, tab + 1 - line.p));
    right = !line.n || tab;
  }
  Look *looks = right ? look_at_all(S("dist"), &paths) : NULL;
  for (size_t i = 0; right && i < paths.count; i++) right = looks[i].stamp != 0;
  if (!right) known_assets = (Str){0};
}
static void add_known(void) { // up to the empty line
  while (known_assets.n) {
    Str line = next_line(&known_assets);
    if (!line.n) return;
    size_t tab = (const char *)memchr(line.p, '\t', line.n) - line.p;
    add_asset((Str){line.p, tab}, (Str){NULL, 0}, from(line, tab + 1));
  }
}
static void keep_assets(size_t images, size_t after) { // where those start, and what follows them
  Buf now = {0};
  List paths = {0};
  add_stamp(&now, '=', asset_stamp), add_char(&now, '\n');
  for (size_t i = 0; i < asset_names.list.count; i++) {
    if (i == after) add_char(&now, '\n');
    if (i >= images && i < after) continue;
    add(&now, asset_names.list.items[i]), add_char(&now, '\t'), add(&now, asset_paths.items[i]), add_char(&now, '\n');
    push(&paths, asset_paths.items[i]);
  }
  if (paths.count) qsort(paths.items, paths.count, sizeof(Str), by_text);
  for (Str rest = old_assets; rest.n;) { // what no file is made into any more
    Str line = next_line(&rest);
    const char *tab = memchr(line.p, '\t', line.n);
    Str path = tab ? from(line, tab + 1 - line.p) : S("");
    if (!starts(path, S("/assets/")) || find_text(path.p, path.n, "..", 2)) continue;
    if (!paths.count || !bsearch(&path, paths.items, paths.count, sizeof(Str), by_text)) unlink(text("dist%.*s", ARG(path)).p);
  }
  if (old_assets.n < 18 || !same(from(as_str(now), 18), from(old_assets, 18))) remake = state_changed = 1; // pages have the paths
  write_file(ASSETS, as_str(now));
}

static void make_assets(void) {
  mix(&asset_stamp, shared_program_stamp);
  find_assets();
  int known = known_assets.p != NULL;
  if (known) add_known();
  else make_css(), copy_assets("js", "js");
  size_t images = asset_names.list.count;
  make_images(processors());
  if (!make_all && !remake && (!modified(DRAFTS) || (beside_pages.count && !modified(LINKED)))) remake = state_changed = 1, drop_state();
  size_t after = asset_names.list.count;
  if (known) add_known();
  else copy_assets("markdown", "markdown"), keep_assets(images, after);
}

static void write_manifest(void) { // as the plugin's: images without their folders
  Buf b = {0};
  add(&b, S("{"));
  for (size_t i = 0; i < asset_names.list.count; i++) {
    Str name = asset_names.list.items[i], images = S("/assets/images/");
    if (!starts(name, S("/assets/"))) continue;
    if (starts(name, images) && memchr(name.p + images.n, '/', name.n - images.n)) continue;
    add(&b, b.n > 1 ? S(",\n  ") : S("\n  "));
    add_json_text(&b, asset_names.list.items[i]), add(&b, S(": ")), add_json_text(&b, asset_paths.items[i]);
  }
  add(&b, asset_names.list.count ? S("\n}") : S("}"));
  write_changed("dist/asset-manifest.json", as_str(b));
}

#include "dev.h"

static int build(void) { // returns what the program does
  if (all_told && stamp_of(STATE, &(int64_t){0}) != state_stamp) all_told = 0; // another build wrote it
  struct timespec start, stop;
  clock_gettime(CLOCK_MONOTONIC, &start);
  started_before(&start);
  struct timespec now;
#ifdef CLOCK_REALTIME_COARSE
  clock_gettime(CLOCK_REALTIME_COARSE, &now);
#else
  clock_gettime(CLOCK_REALTIME, &now);
#endif
  started = now.tv_sec * 1000000000LL + now.tv_nsec;
  md_start();
  shared_stamp = hash(S(VERSION));
  shared("routes.config.json");
  shared("site.json");
  Json *config = read_json("routes.config.json"), *site = settings = read_json("site.json");
  if (!config) fail("there is no routes.config.json here: `plumelet new my-site` makes a site to start from");
  site_url = text_for(get(site, S("siteUrl")), S(""));
  default_layout = text_for(get(site, S("layout")), S(""));
  if (!default_layout.n) default_layout = S("main");
  makes_folders = is_on(site, "folders"), highlights = is_on(site, "highlight"), draws = is_on(site, "diagrams");
  rewrite_links = !is(get(site, S("rewriteLinks")), "false");
  image_dimensions = is_on(site, "imageDimensions");
  Json *widest = get(site, S("imageWidth"));
  if (widest && (image_width = atoi(zero_ended(widest->text))) < 1) fail("site.json: imageWidth is how wide images are shown at most, in pixels: 800");
  Json *base = get(config, S("basePath"));
  for (Json *b = base ? base->child : NULL; b; b = b->next) {
    if (locale_count == LOCALES) fail("no more than %d languages", LOCALES);
    locales[locale_count] = b->key;
    bases[locale_count] = b->text;
    const char *file = text("src/data/%.*s.json", ARG(b->key)).p;
    language_stamp[locale_count] = stamp_of(file, &language_time[locale_count]); // before it is read
    data[locale_count++] = read_json(file);
  }
  if (!locale_count) fail("routes.config.json has no basePath");
  Str first = text_for(get(site, S("defaultLocale")), S(""));
  for (int l = 0; l < locale_count; l++) if (same(locales[l], first)) default_locale = l;

  // The texts of the default language stand in for those that others lack
  mix(&shared_stamp, language_stamp[default_locale]);
  if (language_time[default_locale] > shared_time) shared_time = language_time[default_locale];
  shared_program();
  shared_folder("src/layouts");
  shared_folder("src/partials");
  shared_assets();
  load_pages(config);
  load_tags();
  if (makes_folders) paths_as_folders();
  shared_beside_pages();
  check_redirects(), check_feeds();
  compare_with_last();
  prepare_search();
  copy_public();
  make_assets();
  write_manifest();

  int threads = processors();
  if ((size_t)threads > page_count / AT_A_TIME + 1) threads = page_count / AT_A_TIME + 1;
  part_count = threads;
  workers[0].makes_extras = 1;
  if (make_all || remake || page_count * locale_count > 256) start_helpers();
  work(&workers[0]);
  int made = 0, unchanged = 0, touched = 0;
  for (int i = 0; i < threads; i++) {
    if (i && has_helpers) pthread_join(helpers[i], NULL);
    made += workers[i].made;
    unchanged += workers[i].same;
    touched += workers[i].touched;
  }
  if (draft_found && !is_dev) write_drafts(), build_again(&start);
  if (makes_search && (made || state_changed)) write_search();
  publish_linked();
  write_drafts();
  int problems = report(workers, threads);
  if (all_mistaken) shared_stamp = 0;
  // They were looked at one by one: the next build can believe the folders
  int renews = !is_dev && touched > MANY && started > started_before_this + 2000000000LL;
  if (made || state_changed || problems || renews) write_file(STATE, page_list()), unlink(UNFINISHED);
  clock_gettime(CLOCK_MONOTONIC, &stop);
  double us = (stop.tv_sec - start.tv_sec) * 1e6 + (stop.tv_nsec - start.tv_nsec) / 1e3;
  printf("%d pages made, %d unchanged, in %.*f %s\n", made, unchanged, us >= 1e4 && us < 1e5, us < 1e4 ? us : us / 1e3, us < 1e4 ? "µs" : "ms");
  if (eta_pages.count) printf("src/pages/%.*s%s not made: rename to .html, and build again to see what to write\n", ARG(eta_pages.items[0]), eta_pages.count > 1 ? text(" and %zu more .eta files are", eta_pages.count - 1).p : " is");
  if (drafts.list.count && !is_dev) printf("%zu draft%s left out: `plumelet dev` shows %s\n", drafts.list.count, drafts.list.count > 1 ? "s are" : " is", drafts.list.count > 1 ? "them" : "it");
  if (not_drawn_in) {
    Str file = pages[(not_drawn_in - 1) / locale_count].file[(not_drawn_in - 1) % locale_count];
    printf("a diagram in src/pages/%.*s stays code: only flowcharts are drawn, and only what is common in them\n", ARG(file));
  }
#ifdef CHECK_PLANS
  int planned = 0;
  for (int i = 0; i < threads; i++) planned += workers[i].planned;
  printf("%d of them by a plan\n", planned);
#endif
  return problems && same(text_for(get(settings, S("checks")), S("")), S("error"));
}

#include "../build/starter.h"

static int make_new(const char *folder, int is_docs) {
  DIR *d = opendir(folder);
  for (struct dirent *e; d && (e = readdir(d));) {
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && strcmp(e->d_name, ".git")) fail("%s has files already", folder);
  }
  if (d) closedir(d);
  for (const StarterFile *f = is_docs ? DOCS : STARTER; f->path; f++) {
    write_file(text("%s/%s", folder, f->path).p, (Str){(const char *)f->data, f->size});
  }
  write_file(text("%s/.gitignore", folder).p, S("dist\n.plumelet\n"));
  printf("%s, in %s. To see it, and what you change in it:\n\n  plumelet dev %s\n", is_docs ? "A documentation site" : "A site in two languages", folder, folder);
  return 0;
}

#include "help.h"

// A static program sorts its tables for C++ exceptions each time it starts, and so
// reads all of them. There are none here: build.sh has the linker call these.
void __wrap___register_frame_info(const void *tables, void *object);
void *__wrap___deregister_frame_info(const void *tables);
void __wrap___register_frame_info(const void *tables, void *object) { (void)tables, (void)object; }
void *__wrap___deregister_frame_info(const void *tables) { (void)tables; return NULL; }

int main(int argc, char **argv) {
#ifdef __GLIBC__
  // Memory in large steps: a thread else asks for 4 KB more, dozens of times
  mallopt(M_TOP_PAD, 1 << 20), mallopt(M_TRIM_THRESHOLD, 1 << 30), mallopt(M_MMAP_THRESHOLD, 1 << 25);
#endif
  enum { BUILD, DEV, PREVIEW, NEW } command = BUILD;
  int port = -1, is_docs = 0;
  const char *folder = NULL;
  for (int i = 1; i < argc; i++) {
    char *arg = argv[i];
    if (i == 1 && !strcmp(arg, "help")) return help(argc > 2 ? argv[2] : NULL);
    if (!strcmp(arg, "--all")) make_all = 1;
    else if (i == 1 && !strcmp(arg, "dev")) command = DEV;
    else if (i == 1 && !strcmp(arg, "preview")) command = PREVIEW;
    else if (i == 1 && !strcmp(arg, "new")) command = NEW;
    else if (command == NEW && !strcmp(arg, "--docs")) is_docs = 1;
    else if (!strcmp(arg, "--help") || !strcmp(arg, "-h")) return help(NULL);
    else if (!strcmp(arg, "--version")) return puts(VERSION), 0;
    else if (!strcmp(arg, "--port") && i + 1 < argc) {
      char *end;
      port = strtol(argv[++i], &end, 10);
      if (*end || port < 0 || port > 65535) fail("%s is no port", argv[i]);
    } else if (*arg == '-' || folder) {
      return fprintf(stderr, *arg == '-' ? "there is no %s. Help: plumelet --help\n" : "one folder at a time: what is %s? Help: plumelet --help\n", arg), 2;
    }
    else folder = arg;
  }
  if (command == NEW) return folder ? make_new(folder, is_docs) : (fputs(USAGE, stderr), 2);
  if (folder && chdir(folder)) fail("%s: %s", folder, strerror(errno));
  if (command == BUILD) return build();
  if (command == PREVIEW && access("dist", F_OK)) fail("there is no dist here: `plumelet` makes it");
  is_preview = command == PREVIEW, is_dev = command == DEV;
  return serve(port);
}
