// pictures.h: src/assets/images. Each gets its hash in its name; photos also get
// smaller, and a WebP version, which has smaller ones of its own. That is slow, so it is done once: .plumelet/cache
// keeps the results, and .plumelet/images what each file was. One that did not
// change since is not even read. `plumelet dev` does not wait for it: what the
// cache lacks is shown as it is, until the next `plumelet`. Included by plumelet.c.
#include "images.h"

#define PICTURES ".plumelet/images"
#define CACHE ".plumelet/cache"

#define BESIDE "../../pages/" // from there to the images next to pages

typedef struct {
  Str name, file;        // in src/assets/images; and without its folders
  long long size, time;
  Str path, webp;        // where they are on the site; no `webp`: there is none
  Str sized[SIZES];      // the WebP with less pixels, or none
  int width, height;     // of the WebP
  int shrinks, has_webp; // whether to try
  int has_own_webp;      // made by hand
  int made;              // 1: now, 2: it was broken
  int waits;             // as it is, until a build that is not for dev
  int is_linked;         // of those next to pages: one has it
  size_t before, after;
} Picture;

// A picture as its files: the image, its WebP, and that in each width
#define VERSIONS (2 + SIZES)
static Str version_of(const Picture *p, int k) { return k == 0 ? p->path : k == 1 ? p->webp : p->sized[k - 2]; }
static int is_version(const Picture *p, Str path) {
  for (int k = 0; k < VERSIONS; k++) if (same(version_of(p, k), path)) return path.n > 0;
  return 0;
}
static const char *output_at(Str path) { return text("dist%.*s", ARG(path)).p; }
static int all_there(const Picture *p) {
  for (int k = 0; k < VERSIONS; k++) if (version_of(p, k).n && !modified(output_at(version_of(p, k)))) return 0;
  return 1;
}

static Picture *pictures;
static size_t picture_count, make_count, next_picture;
static Picture **to_make; // large ones first: one that starts last would be waited for
static int many, spare; // spare: more processors than images to make
static pthread_mutex_t picture_lock = PTHREAD_MUTEX_INITIALIZER;

static Str extension_of(Str file) {
  const char *dot = memrchr(file.p, '.', file.n);
  return dot ? from(file, dot - file.p) : S("");
}
static int is_photo(Str file) {
  Str e = extension_of(file);
  return (e.n == 4 && (!strncasecmp(e.p, ".png", 4) || !strncasecmp(e.p, ".jpg", 4))) || (e.n == 5 && !strncasecmp(e.p, ".jpeg", 5));
}

// Whole or not at all: a build that is stopped leaves no half of a file
static void keep(Str path, Str content) {
  static int count;
  Str unfinished = text("%.*s.%d.new", ARG(path), NEXT(count));
  write_file(unfinished.p, content);
  if (rename(unfinished.p, path.p)) fail("%s: %s", path.p, strerror(errno));
}

static const char *source_of(Picture *p) {
  return starts(p->name, S(BESIDE)) ? text("src/%.*s", ARG(from(p->name, 6))).p : text("src/assets/images/%.*s", ARG(p->name)).p;
}
static Str cache_of(Str hash, long long size) { return text(CACHE "/%.*s-%lld-" IMAGES_VERSION, ARG(hash), size); }
// A page shows the WebP of an image next to it, and nothing can ask for the other:
// making that took half of the time
static int is_only_webp(const Picture *p) { return p->has_webp && starts(p->name, S(BESIDE)); }
static Str cached_as(Picture *p) { // the hash is in its path
  size_t n = p->path.n - extension_of(p->path).n;
  return cache_of((Str){p->path.p + n - 8, 8}, p->size);
}

// What goes to dist/ for one that was made before
static Str cached_webp(Str cached, int k) { return k == 1 ? text("%.*s.webp", ARG(cached)) : text("%.*s-%d.webp", ARG(cached), WIDTHS[k - 2]); }
static void read_picture(Picture *p, int k, Buf *b) {
  if (k) {
    if (!read_into(b, cached_webp(cached_as(p), k).p, 0)) fail("%s is gone", CACHE);
  } else if (!p->shrinks || p->waits || !read_into(b, cached_as(p).p, 0) || !b->n) {
    if (!read_into(b, source_of(p), 0)) fail("%s is gone", source_of(p));
  }
}

static void make_picture(Picture *p) {
  Buf original = {0}, small = {0}, webp = {0}, sized[SIZES] = {0};
  int is_beside = starts(p->name, S(BESIDE));
  const char *source = source_of(p);
  if (!read_into(&original, source, 0)) fail("%s is gone", source);
  Str hash = short_hash(as_str(original)), extension = extension_of(p->file);
  Str base = {p->file.p, p->file.n - extension.n};
  p->path = text("/assets/images/%.*s.%.*s%.*s", ARG(base), ARG(hash), ARG(extension));
  p->webp = S("");
  for (int i = 0; i < SIZES; i++) p->sized[i] = S("");
  Str result = as_str(original);
#ifndef NO_IMAGES
  if (p->shrinks) {
    Str cached = cache_of(hash, original.n);
    // The WebP comes last: with it, all were there. An empty one stands for "no use".
    int is_cached = read_into(&webp, cached_webp(cached, 1).p, 0) && ((is_only_webp(p) && webp.n) || read_into(&small, cached.p, 0));
    for (int i = 0; i < SIZES && is_cached; i++) is_cached = read_into(&sized[i], cached_webp(cached, 2 + i).p, 0);
    if (!is_cached && is_dev) {
      webp.n = small.n = 0;
      p->waits = 1;
    } else if (!is_cached) {
      static int told;
      if (many && !SET_ONCE(told)) puts("making images smaller: this is only slow the first time"), fflush(stdout);
      Shrunk made;
      p->made = image_shrink((const uint8_t *)original.p, original.n, spare, is_only_webp(p), &made) ? 1 : 2;
      small = (Buf){(char *)made.same_kind.p, made.same_kind.n, 0}, webp = (Buf){(char *)made.webp.p, made.webp.n, 0};
      for (int i = 0; i < SIZES; i++) sized[i] = (Buf){(char *)made.sized[i].p, made.sized[i].n, 0};
      if (p->made == 1) {
        for (int i = 0; i < SIZES; i++) keep(cached_webp(cached, 2 + i), as_str(sized[i]));
        if (!is_only_webp(p) || !webp.n) keep(cached, as_str(small));
        keep(cached_webp(cached, 1), as_str(webp));
      }
    }
    if (small.n) result = as_str(small);
    if (webp.n && p->has_webp) {
      p->webp = text("/assets/images/%.*s.%.*s.webp", ARG(base), ARG(hash));
      if (!webp_size((const uint8_t *)webp.p, webp.n, &p->width, &p->height)) fail("%.*s.webp is no WebP: delete %s", ARG(cached), CACHE);
      for (int i = 0; i < SIZES; i++) if (sized[i].n) p->sized[i] = text("/assets/images/%.*s-%d.%.*s.webp", ARG(base), WIDTHS[i], ARG(hash));
    }
    p->before = original.n, p->after = webp.n ? webp.n : result.n;
  }
#endif
  // Next to pages: only what is online already. Others when a page has them: linked.h
  for (int k = 0; k < VERSIONS; k++) {
    Str path = version_of(p, k);
    if (!k && is_only_webp(p) && webp.n) continue; // if it is there, it is that of src/assets/images
    if (p->waits && modified(output_at(path))) continue; // the same image in another folder may be small there
    if (path.n && (!is_beside || modified(output_at(path)))) write_file(output_at(path), k == 0 ? result : as_str(k == 1 ? webp : sized[k - 2]));
  }
  free(original.p), free(small.p), free(webp.p);
  for (int i = 0; i < SIZES; i++) free(sized[i].p);
}

static int by_work(const void *a, const void *b) { // the cheap ones, that are only copied, last
  const Picture *x = *(Picture *const *)a, *y = *(Picture *const *)b;
  if (x->shrinks != y->shrinks) return y->shrinks - x->shrinks;
  return x->size != y->size ? (x->size < y->size) - (x->size > y->size) : (x > y) - (x < y);
}
static void *make_pictures(void *unused) {
  (void)unused;
  for (;;) {
    pthread_mutex_lock(&picture_lock);
    Picture *p = next_picture < make_count ? to_make[next_picture++] : NULL;
    pthread_mutex_unlock(&picture_lock);
    if (!p) return NULL;
    make_picture(p);
  }
}

static void forget_others(Str old) {
  List now = {0};
  for (size_t i = 0; i < picture_count; i++) {
    for (int k = 0; k < VERSIONS; k++) if (version_of(&pictures[i], k).n) push(&now, version_of(&pictures[i], k));
  }
  if (now.count) qsort(now.items, now.count, sizeof(Str), by_text);
  while (old.n) {
    Str line = next_line(&old);
    for (int i = 0; line.n; i++) {
      const char *tab = memchr(line.p, '\t', line.n);
      Str part = {line.p, tab ? (size_t)(tab - line.p) : line.n};
      line = from(line, part.n + (tab != NULL));
      // Only what is inside, whatever the file says
      if (i < 2 || !starts(part, S("/assets/images/")) || find_text(part.p, part.n, "..", 2)) continue;
      if (!now.count || !bsearch(&part, now.items, now.count, sizeof(Str), by_text)) unlink(text("dist%.*s", ARG(part)).p);
    }
  }
}

// What no picture uses any more goes after a month: another branch may need it
static void tidy_cache(void) {
  List list = files_in(CACHE), used = {0};
  for (size_t i = 0; i < picture_count; i++) {
    Picture *p = &pictures[i];
    Str base = {p->path.p, p->path.n - extension_of(p->path).n};
    push(&used, text("%.*s-%lld-" IMAGES_VERSION, 8, base.p + base.n - 8, p->size));
  }
  if (used.count) qsort(used.items, used.count, sizeof(Str), by_text);
  for (size_t i = 0; i < list.count; i++) {
    Str name = list.items[i], key = ends(name, S(".webp")) ? (Str){name.p, name.n - 5} : name;
    for (int k = 0; k < SIZES; k++) {
      Str width = text("-%d", WIDTHS[k]);
      if (key.n < name.n && ends(key, width)) { key.n -= width.n; break; }
    }
    if (used.count && bsearch(&key, used.items, used.count, sizeof(Str), by_text)) continue;
    const char *path = text(CACHE "/%.*s", ARG(name)).p;
    if (modified(path) < (time(NULL) - 30 * 86400LL) * 1000000000LL) unlink(path);
  }
}

static void make_images(int threads) {
  int shrink = wanted("images", 1);
#ifdef NO_IMAGES
  shrink = 0;
#endif
  struct timespec start, stop;
  clock_gettime(CLOCK_MONOTONIC, &start);
  Buf old = {0};
  read_into(&old, PICTURES, 0);
  Str first = text("version " IMAGES_VERSION " %s\n", shrink ? "small" : "as they are"), known = S("");
  if (starts(as_str(old), first)) known = from(as_str(old), first.n);
  size_t beside = beside_pages.count;
  pictures = alloc((asset_files.count + beside + 1) * sizeof(Picture));
  to_make = alloc((asset_files.count + beside + 1) * sizeof(*to_make));
  size_t slow = 0, copied = 0;
  for (size_t i = 0; i < beside + asset_files.count; i++) { // these are in order
    Str name;
    Look look;
    if (i < beside) {
      name = GLUE(S(BESIDE), beside_pages.items[i]), look = beside_looks[i];
    } else {
      name = asset_files.items[i - beside], look = asset_looks[i - beside];
      if (!starts(name, S("images/"))) continue;
      name = from(name, 7);
    }
    const char *slash = memrchr(name.p, '/', name.n);
    Picture *p = &pictures[picture_count];
    *p = (Picture){.name = name, .file = slash ? from(name, slash + 1 - name.p) : name};
    if (!extension_of(p->file).n) continue;
    if (!look.stamp) continue;
    p->size = look.size, p->time = look.time;
    p->shrinks = shrink && is_photo(p->file);
    p->has_webp = p->shrinks;
    picture_count++;
  }
  // A .webp made by hand is used instead
  List own_webp = {0};
  int waited_for = 0;
  for (size_t i = 0; i < picture_count; i++) if (ends(pictures[i].file, S(".webp")) && !starts(pictures[i].name, S(BESIDE))) push(&own_webp, pictures[i].file);
  if (own_webp.count) qsort(own_webp.items, own_webp.count, sizeof(Str), by_text);
  for (size_t i = 0; i < picture_count; i++) {
    Picture *p = &pictures[i];
    Str extension = extension_of(p->file), own = text("%.*s.webp", (int)(p->file.n - extension.n), p->file.p);
    if (own_webp.count && bsearch(&own, own_webp.items, own_webp.count, sizeof(Str), by_text)) p->has_webp = 0, p->has_own_webp = 1;
    // Both lists are in order of name. A line: name, size and time, path, WebP,
    // its width and height, and the path in each width.
    Str was = S(""), line = S("");
    while (known.n) {
      Str rest = known;
      line = next_line(&rest);
      const char *tab = memchr(line.p, '\t', line.n);
      was = (Str){line.p, tab ? (size_t)(tab - line.p) : line.n};
      if (compare(was, p->name) >= 0) break;
      known = rest;
    }
    Str state = text("\t%lld %lld%s\t", p->size, p->time, p->has_webp ? "" : " one"), waited = text("\t%lld %lld later\t", p->size, p->time);
    int is_known = known.n && same(was, p->name);
    if (is_known && starts(from(line, was.n), waited)) {
      if (is_dev) p->waits = 1, state = waited;
      else waited_for = 1;
    }
    if (is_known && starts(from(line, was.n), state)) {
      line = from(line, was.n + state.n);
      Str parts[VERSIONS + 1] = {0};
      int count = 0;
      for (Str rest = line; count < VERSIONS + 1;) {
        const char *tab = memchr(rest.p, '\t', rest.n);
        parts[count++] = (Str){rest.p, tab ? (size_t)(tab - rest.p) : rest.n};
        if (!tab) break;
        rest = from(rest, tab + 1 - rest.p);
      }
      if (count == VERSIONS + 1 && sscanf(zero_ended(parts[2]), "%d %d", &p->width, &p->height) == 2) {
        p->path = parts[0], p->webp = parts[1];
        for (int k = 0; k < SIZES; k++) p->sized[k] = parts[3 + k];
        int is_there = all_there(p);
        if (!is_there && starts(p->name, S(BESIDE))) {
          is_there = !p->shrinks || p->waits || (is_only_webp(p) && p->webp.n) || modified(cached_as(p).p);
          for (int k = 1; k < VERSIONS && is_there && p->shrinks && !p->waits; k++) is_there = modified(cached_webp(cached_as(p), k).p) != 0;
        }
        if (!is_there) p->path = p->webp = (Str){0};
      }
    }
    if (!p->path.n) to_make[make_count++] = p, slow += p->shrinks, copied += p->size, p->waits = 0;
  }
  many = slow > 20, spare = (size_t)threads > slow;

  if (make_count) qsort(to_make, make_count, sizeof(*to_make), by_work);
  pthread_t ids[THREADS];
  pthread_attr_t attributes;
  pthread_attr_init(&attributes);
  pthread_attr_setstacksize(&attributes, 8 << 20);
  // One for each to make smaller, or for each 256 KB that are only read and copied
  size_t needed = slow > copied >> 18 ? slow : copied >> 18;
  if (needed > make_count) needed = make_count;
  if ((size_t)threads > needed) threads = needed ? needed : 1;
  for (int i = 1; i < threads; i++) if (pthread_create(&ids[i], &attributes, make_pictures, NULL)) fail("cannot start a thread");
  if (make_count) make_pictures(NULL);
  for (int i = 1; i < threads; i++) pthread_join(ids[i], NULL);

  Buf now = {0};
  add(&now, first);
  size_t made = 0, before = 0, after = 0, waiting = 0;
  for (size_t i = 0; i < picture_count; i++) {
    Picture *p = &pictures[i];
    Str base = {p->file.p, p->file.n - extension_of(p->file).n};
    int is_beside = starts(p->name, S(BESIDE));
    if (is_beside) add_asset(GLUE(S("/pages/"), from(p->name, strlen(BESIDE))), (Str){NULL, 0}, p->webp.n ? p->webp : p->path);
    else add_asset(GLUE(S("/assets/images/"), p->file), (Str){NULL, 0}, p->path);
    // Who asks for a WebP that there is not gets the image itself
    Str webp = p->webp.n ? p->webp : is_photo(p->file) && !p->has_own_webp ? p->path : S("");
    if (webp.n && !is_beside) add_asset(GLUE(S("/assets/images/"), base, S(".webp")), (Str){NULL, 0}, webp);
    if (p->name.n > p->file.n && !is_beside) { // with its folder as well: two of them can have an `image.png`
      add_asset(GLUE(S("/assets/images/"), p->name), (Str){NULL, 0}, p->path);
      base = (Str){p->name.p, p->name.n - extension_of(p->name).n};
      if (webp.n) add_asset(GLUE(S("/assets/images/"), base, S(".webp")), (Str){NULL, 0}, webp);
    }
    if (p->made == 2) printf("src/%.*s: is no good image, and is copied as it is\n", ARG(is_beside ? from(p->name, 6) : GLUE(S("assets/images/"), p->name)));
    waiting += p->waits;
    if (p->made == 1) made++, before += p->before, after += p->after;
    add(&now, text("%.*s\t%lld %lld%s\t%.*s\t%.*s\t%d %d", ARG(p->name), p->size, p->time, p->waits ? " later" : p->has_webp ? "" : " one", ARG(p->path), ARG(p->webp), p->width, p->height));
    for (int k = 0; k < SIZES; k++) add_char(&now, '\t'), add(&now, p->sized[k]);
    add_char(&now, '\n');
    if (p->webp.n) {
      Buf set = {0};
      for (int k = 0; k < SIZES; k++) if (p->sized[k].n) add_path(&set, p->sized[k]), add(&set, text(" %dw, ", WIDTHS[k]));
      if (set.n) add_path(&set, p->webp), add(&set, text(" %dw", p->width));
      add_sized(p->webp, as_str(set), p->width, p->height), add_sized(p->path, as_str(set), p->width, p->height);
    }
  }
  if (waited_for) remake = state_changed = 1, drop_state(); // pages have the paths
  if (!same(as_str(now), as_str(old))) {
    if (waiting) printf("%zu image%s as %s: `plumelet` makes %s smaller\n", waiting, waiting > 1 ? "s stay" : " stays", waiting > 1 ? "they are" : "it is", waiting > 1 ? "them" : "it");
    forget_others(as_str(old));
    tidy_cache();
    write_file(PICTURES, as_str(now));
  }
  clock_gettime(CLOCK_MONOTONIC, &stop);
  if (made) {
    printf("%zu image%s made smaller, %.0f KB to %.0f KB, in %.0f ms\n", made, made > 1 ? "s" : "", before / 1e3, after / 1e3,
           (stop.tv_sec - start.tv_sec) * 1e3 + (stop.tv_nsec - start.tv_nsec) / 1e6);
  }
}
