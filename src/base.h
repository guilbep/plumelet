// base.h: strings, buffers, files and JSON. Nothing is freed: the program ends
// when the site is built.
#pragma once
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>
#include "markdown.h" // find_text

// With threads, glibc surrounds each of these with work for pthread_cancel(),
// which nothing here uses: 1% of a build
#if defined(__linux__) && defined(__x86_64__) || defined(__linux__) && defined(__aarch64__)
#include <sys/syscall.h>
#define open_file(from, path, flags, mode) ((int)syscall(SYS_openat, from, path, flags, mode))
#define read_file(f, to, n) ((ssize_t)syscall(SYS_read, f, to, n))
#define write_some(f, parts, n) ((ssize_t)syscall(SYS_writev, f, parts, n))
#define close_file(f) syscall(SYS_close, f)
#else
#define open_file openat
#define read_file read
#define write_some writev
#define close_file close
#endif

#ifndef __has_feature
#define __has_feature(x) 0
#endif
#if defined(__SANITIZE_ADDRESS__) || __has_feature(address_sanitizer)
__attribute__((weak)) const char *__asan_default_options(void) { return "detect_leaks=0"; }
#endif

typedef struct { const char *p; size_t n; } Str;
typedef struct { char *p; size_t n, room; } Buf;

#define S(literal) ((Str){literal, sizeof(literal) - 1})
#define ARG(s) (int)(s).n, (s).p // for %.*s

static void fail(const char *format, ...) {
  va_list args;
  va_start(args, format);
  fputs("error: ", stderr);
  vfprintf(stderr, format, args);
  fputc('\n', stderr);
  exit(1);
}

#ifdef __TINYC__ // it has none, so plumelet.c starts no threads with it
#define PER_THREAD
static int set_once(int *flag) { return (*flag)++; }
#define SET_ONCE(flag) set_once(&(flag))
#define NEXT(count) (count)++
#define LATEST(number) (number)
#define SHARE(number, value) ((number) = (value))
#define PREFETCH(address) ((void)0)
#else
#define PER_THREAD __thread
// What it was. Only looks when it can: threads that write to one place wait for each other.
#define SET_ONCE(flag) (__atomic_load_n(&(flag), __ATOMIC_RELAXED) || __atomic_exchange_n(&(flag), 1, __ATOMIC_RELAXED))
#define NEXT(count) __atomic_fetch_add(&(count), 1, __ATOMIC_RELAXED)
// Who sees the number that SHARE() wrote also sees all that was written before it
#define LATEST(number) __atomic_load_n(&(number), __ATOMIC_ACQUIRE)
#define SHARE(number, value) __atomic_store_n(&(number), value, __ATOMIC_RELEASE)
#define PREFETCH(address) __builtin_prefetch(address)
#endif

// Zeroed memory. Small pieces come from one block: there are many.
static void *alloc(size_t size) {
  static PER_THREAD struct { char *p; size_t left; } block;
  size = (size + 15) & ~(size_t)15;
#ifndef CHECK_PLANS // the sanitizers see more when each has its own
  if (size <= 1024) {
    if (block.left < size) {
      if (!(block.p = calloc(1, block.left = 1 << 16))) fail("out of memory");
    }
    block.left -= size;
    block.p += size;
    return block.p - size;
  }
#endif
  void *p = calloc(1, size ? size : 1);
  if (!p) fail("out of memory");
  return p;
}

static Str str(const char *text) { return (Str){text, strlen(text)}; }
static int same(Str a, Str b) { return a.n == b.n && (!a.n || !memcmp(a.p, b.p, a.n)); }
static int starts(Str s, Str with) { return s.n >= with.n && (!with.n || !memcmp(s.p, with.p, with.n)); }
static int ends(Str s, Str with) { return s.n >= with.n && (!with.n || !memcmp(s.p + s.n - with.n, with.p, with.n)); }
static Str from(Str s, size_t i) { return (Str){s.p + i, s.n - i}; }
static int blank(char c) { return c == ' ' || (c >= 9 && c <= 13); }
static Str trim(Str s) {
  while (s.n && blank(*s.p)) s = from(s, 1);
  while (s.n && blank(s.p[s.n - 1])) s.n--;
  return s;
}
static Str next_line(Str *s) {
  const char *end = s->n ? memchr(s->p, '\n', s->n) : NULL;
  Str line = {s->p, end ? (size_t)(end - s->p) : s->n};
  *s = from(*s, line.n + (end != NULL));
  return line;
}
static int compare(Str a, Str b) {
  size_t n = a.n < b.n ? a.n : b.n;
  int order = n ? memcmp(a.p, b.p, n) : 0;
  return order ? order : (a.n > b.n) - (a.n < b.n);
}
static char *zero_ended(Str s) {
  char *copy = alloc(s.n + 1);
  if (s.n) memcpy(copy, s.p, s.n);
  return copy;
}
static Str text(const char *format, ...) {
  va_list args;
  char *p;
  va_start(args, format);
  int n = vasprintf(&p, format, args);
  if (n < 0) fail("out of memory");
  return (Str){p, n};
}

// The texts one after the other, and a zero byte
#define GLUE(...) glue((Str[]){__VA_ARGS__}, sizeof((Str[]){__VA_ARGS__}) / sizeof(Str))
static Str glue(const Str *parts, size_t count) {
  size_t n = 0;
  for (size_t i = 0; i < count; i++) n += parts[i].n;
  char *p = alloc(n + 1), *o = p;
  for (size_t i = 0; i < count; i++) {
    if (parts[i].n) memcpy(o, parts[i].p, parts[i].n);
    o += parts[i].n;
  }
  return (Str){p, n};
}

static void reserve(Buf *b, size_t more) {
  if (b->n + more <= b->room) return;
  b->room = (b->n + more) * 2 + 64;
  if (!(b->p = realloc(b->p, b->room))) fail("out of memory");
}
static void add(Buf *b, Str s) {
  reserve(b, s.n);
  if (s.n) memcpy(b->p + b->n, s.p, s.n);
  b->n += s.n;
}
static void add_char(Buf *b, char c) {
  reserve(b, 1);
  b->p[b->n++] = c;
}
static Str as_str(Buf b) { return (Str){b.p, b.n}; }

// Text of a page or attribute: what Eta escapes, the same way
static void add_escaped(Buf *b, Str s) {
  size_t from = 0;
  for (size_t i = 0; i < s.n; i++) {
    Str as;
    if ((unsigned char)s.p[i] > '>') continue; // letters
    switch (s.p[i]) {
      case '&': as = S("&amp;"); break;
      case '<': as = S("&lt;"); break;
      case '>': as = S("&gt;"); break;
      case '"': as = S("&quot;"); break;
      case '\'': as = S("&#39;"); break;
      default: continue;
    }
    add(b, (Str){s.p + from, i - from}), add(b, as);
    from = i + 1;
  }
  add(b, (Str){s.p + from, s.n - from});
}

#ifdef __APPLE__ // what it lacks
#define MSG_NOSIGNAL 0
static void *memrchr(const void *p, int c, size_t n) {
  for (const char *s = p; n--;) if (s[n] == (char)c) return (char *)s + n;
  return NULL;
}
#endif

// ---- Files

#ifdef __APPLE__
#define st_mtim st_mtimespec
#define st_ctim st_ctimespec
#endif

// For each part of `dist/en/docs/a.html` the system looks in its table of names, and
// with a million files that is slow. So while it makes pages, a thread keeps the
// folders open that it was in last, and names files from there. Opening a folder
// takes as long as some files: only at the fourth one in it.
typedef struct { int f, uses; size_t n; char path[240]; } Folder; // f: 0: not open
enum { FOLDERS = 4 };
static PER_THREAD struct { int is_on, next; Folder list[FOLDERS]; } near;
static int near_folder(const char **path) { // and the path is the name in it then
  if (!near.is_on) return AT_FDCWD;
  const char *slash = strrchr(*path, '/');
  size_t n = slash ? slash - *path : 0;
  if (!n || n >= sizeof(near.list[0].path)) return AT_FDCWD;
  for (int i = 0; i < FOLDERS; i++) {
    Folder *folder = &near.list[i];
    if (folder->n != n || memcmp(folder->path, *path, n)) continue;
    if (!folder->f && ++folder->uses == 4) {
      int f = open(folder->path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
      if (f > 0) folder->f = f;
    }
    if (!folder->f) return AT_FDCWD;
    *path = slash + 1;
    return folder->f;
  }
  Folder *folder = &near.list[near.next++ % FOLDERS];
  if (folder->f) close(folder->f);
  folder->f = 0, folder->uses = 1, folder->n = n;
  memcpy(folder->path, *path, n), folder->path[n] = 0;
  return AT_FDCWD;
}
static void leave_folders(void) {
  for (int i = 0; i < FOLDERS; i++) if (near.list[i].f) close(near.list[i].f);
  memset(&near, 0, sizeof(near));
}
static int look_from_folder(const char *path, struct stat *s) { // as stat()
  int from = near_folder(&path);
  return fstatat(from, path, s, 0);
}

static int64_t modified(const char *path) { // in nanoseconds; 0: there is none
  struct stat s;
  if (look_from_folder(path, &s) || !S_ISREG(s.st_mode)) return 0;
  return s.st_mtim.tv_sec * 1000000000LL + s.st_mtim.tv_nsec;
}

// A number for its size and date, which is another one once it changed. Newer is
// not enough to ask for: a file that is moved here keeps its old date.
typedef struct { int64_t size, time; uint64_t stamp; } Look; // all 0: there is none
static Look look_of(const struct stat *s) {
  int64_t time = s->st_mtim.tv_sec * 1000000000LL + s->st_mtim.tv_nsec;
  uint64_t h = ((uint64_t)time ^ (uint64_t)s->st_size * 0x9E3779B97F4A7C15u) * 0xBF58476D1CE4E5B9u;
  h ^= h >> 31;
  return (Look){s->st_size, time, h + !h};
}
static Look look_at(const char *path) {
  struct stat s;
  return look_from_folder(path, &s) || !S_ISREG(s.st_mode) ? (Look){0} : look_of(&s);
}
static uint64_t stamp_of(const char *path, int64_t *newest) {
  Look look = look_at(path);
  if (look.time > *newest) *newest = look.time;
  return look.stamp;
}

// Appends the file, and leaves `slack` zero bytes after it. 0: there is none.
// `look`: what it was like before it was read.
static int read_and_look(Buf *b, const char *path, size_t slack, Look *look) {
  const char *name = path;
  int from = near_folder(&name), f = open_file(from, name, O_RDONLY, 0);
  if (f < 0) {
    if (errno == ENOENT) return 0;
    fail("%s: %s", path, strerror(errno));
  }
  struct stat s;
  if (fstat(f, &s)) fail("%s: %s", path, strerror(errno));
  *look = look_of(&s);
  reserve(b, s.st_size + slack);
  ssize_t n;
  size_t end = b->n + s.st_size;
  while (b->n < end && (n = read_file(f, b->p + b->n, end - b->n)) > 0) b->n += n;
  close_file(f);
  if (slack) memset(b->p + b->n, 0, slack);
  return 1;
}

static int read_into(Buf *b, const char *path, size_t slack) { return read_and_look(b, path, slack, &(Look){0}); }

// Lines that end as on Windows, as the others. The slack stays.
static void unix_lines(Buf *b) {
  if (!b->n || !memchr(b->p, '\r', b->n)) return;
  size_t n = 0;
  for (size_t i = 0; i < b->n; i++) if (b->p[i] != '\r' || i + 1 == b->n || b->p[i + 1] != '\n') b->p[n++] = b->p[i];
  memset(b->p + n, 0, b->n - n);
  b->n = n;
}

static void make_folder_of(const char *path) {
  char copy[4096];
  if (strlen(path) >= sizeof(copy)) fail("%s: too long", path);
  strcpy(copy, path);
  for (char *p = copy + 1; (p = strchr(p, '/')); p++) {
    *p = 0;
    mkdir(copy, 0777);
    *p = '/';
  }
}

// With its folders. Another build may just remove one of them, as it was empty: again
static int open_to_write(const char *path) {
  // Without O_TRUNC: ext4 waits for the disk when a file is emptied and written
  // again, which took 4 times as long as all the rest
  const char *name = path;
  int from = near_folder(&name), f = open_file(from, name, O_WRONLY | O_CREAT, 0666);
  for (int i = 0; f < 0 && errno == ENOENT && i < 100; i++) make_folder_of(path), f = open_file(AT_FDCWD, path, O_WRONLY | O_CREAT, 0666);
  if (f < 0) fail("%s: %s", path, strerror(errno));
  return f;
}

static void write_parts(const char *path, struct iovec *parts, int count, size_t size) { // it changes `parts`
  int f = open_to_write(path);
  while (count) {
    ssize_t n = write_some(f, parts, count < 1024 ? count : 1024);
    if (n < 0) fail("%s: %s", path, strerror(errno));
    for (; count && (size_t)n >= parts->iov_len; count--) n -= parts++->iov_len;
    if (n) parts->iov_base = (char *)parts->iov_base + n, parts->iov_len -= n;
  }
  if (lseek(f, 0, SEEK_END) > (off_t)size && ftruncate(f, size)) fail("%s: %s", path, strerror(errno));
  close_file(f);
}
static void write_file(const char *path, Str content) {
  write_parts(path, &(struct iovec){(char *)content.p, content.n}, content.n > 0, content.n);
}

typedef struct { Str *items; size_t count, room; } List;
static void push(List *list, Str s) {
  if (list->count == list->room) {
    list->room = list->room * 2 + 16;
    list->items = realloc(list->items, list->room * sizeof(Str));
  }
  list->items[list->count++] = s;
}

// ---- Finding by name

static uint64_t hash(Str s) {
  uint64_t h = 1469598103934665603u ^ s.n, part;
  size_t i = 0;
  for (; i + 8 <= s.n; i += 8) memcpy(&part, s.p + i, 8), h = (h ^ part) * 0x9E3779B97F4A7C15u, h ^= h >> 32;
  for (part = 0; i < s.n; i++) part = part << 8 | (unsigned char)s.p[i];
  h = (h ^ part) * 0x9E3779B97F4A7C15u;
  return h ^ h >> 32;
}

// A list whose texts are found without going through it. Open addressing: 0 is
// empty, else the place in the list + 1.
typedef struct { List list; uint32_t *at; size_t room; } Names;
static size_t place_in(const Names *names, Str key) {
  size_t i = hash(key) & (names->room - 1);
  while (names->at[i] && !same(names->list.items[names->at[i] - 1], key)) i = (i + 1) & (names->room - 1);
  return i;
}
static int found_in(const Names *names, Str key) { // its place in the list, or -1
  return names->room ? (int)names->at[place_in(names, key)] - 1 : -1;
}
static void add_name(Names *names, Str key) { // the first of a name is the one that is found
  if ((names->list.count + 1) * 2 > names->room) {
    names->room = names->room ? names->room * 2 : 64;
    names->at = alloc(names->room * sizeof(*names->at));
    for (size_t i = 0; i < names->list.count; i++) {
      size_t place = place_in(names, names->list.items[i]);
      if (!names->at[place]) names->at[place] = i + 1;
    }
  }
  size_t place = place_in(names, key);
  push(&names->list, key);
  if (!names->at[place]) names->at[place] = names->list.count;
}

// Files at any depth, relative to `root`
// (`folders`: those in it go there, and are not gone into)
static void find_files(List *list, const char *root, Str folder, int hidden, List *folders) {
  DIR *d = opendir(GLUE(str(root), S("/"), folder).p);
  if (!d) return;
  for (struct dirent *e; (e = readdir(d));) {
    if (e->d_name[0] == '.' && (!hidden || !e->d_name[1] || !strcmp(e->d_name, ".."))) continue;
    Str path = GLUE(folder, str(e->d_name));
    int type = e->d_type;
    if (type != DT_REG && type != DT_DIR) { // a link, or a file system without types
      struct stat s;
      if (stat(GLUE(str(root), S("/"), path).p, &s)) continue;
      type = S_ISDIR(s.st_mode) ? DT_DIR : DT_REG;
    }
    if (type == DT_DIR && folders) push(folders, GLUE(path, S("/")));
    else if (type == DT_DIR) find_files(list, root, GLUE(path, S("/")), hidden, NULL);
    else push(list, path);
  }
  closedir(d);
}
static int by_text(const void *a, const void *b) { return compare(*(const Str *)a, *(const Str *)b); }

// The same order as with qsort() and by_text(), in a quarter of the time: most
// are told apart by 8 bytes, those after what all begin with
typedef struct { uint64_t key; Str s; } Keyed;
static void sort_texts(List *list) {
  size_t n = list->count, shared = n ? list->items[0].n : 0;
  size_t in_order = 1;
  while (in_order < n && compare(list->items[in_order - 1], list->items[in_order]) <= 0) in_order++;
  if (in_order >= n) return;
  for (size_t i = 1; i < n; i++) {
    size_t k = 0, most = list->items[i].n < shared ? list->items[i].n : shared;
    while (k < most && list->items[i].p[k] == list->items[0].p[k]) k++;
    shared = k;
  }
  Keyed *both = malloc(2 * n * sizeof(Keyed)), *a = both, *b = both + n;
  if (!both) fail("out of memory");
  for (size_t i = 0; i < n; i++) {
    Str s = list->items[i];
    uint64_t key = 0;
    for (size_t k = 0; k < 8; k++) key = key << 8 | (shared + k < s.n ? (unsigned char)s.p[shared + k] : 0);
    a[i] = (Keyed){key, s};
  }
  for (size_t width = 1; width < n; width *= 2) { // pieces that are in order become pieces twice as long
    for (size_t start = 0; start < n; start += 2 * width) {
      size_t x = start, x_end = start + width < n ? start + width : n, y = x_end, y_end = start + 2 * width < n ? start + 2 * width : n;
      for (size_t to = start; to < y_end; to++) {
        int first = y == y_end || (x < x_end && (a[x].key != a[y].key ? a[x].key < a[y].key : compare(a[x].s, a[y].s) <= 0));
        b[to] = first ? a[x++] : a[y++];
      }
    }
    Keyed *swap = a;
    a = b, b = swap;
  }
  for (size_t i = 0; i < n; i++) list->items[i] = a[i].s;
  free(both);
}
static List sorted_files(const char *root, int hidden) {
  List list = {0};
  find_files(&list, root, S(""), hidden, NULL);
  sort_texts(&list);
  return list;
}
static List files_in(const char *root) { return sorted_files(root, 0); }

// ---- JSON

typedef struct Json {
  char type; // '{' '[' '"' or 'x' for the rest, which `text` has as it was
  Str key, text;
  struct Json *child, *next;
  struct Json **index; // of an object with many names: open addressing
  size_t room;
} Json;
typedef struct { const char *p, *end, *file; } JsonIn;

static void json_fail(JsonIn *in) { fail("%s is not valid JSON near \"%.20s\"", in->file, in->p); }
static void json_space(JsonIn *in) { while (in->p < in->end && blank(*in->p)) in->p++; }

static Str json_string(JsonIn *in) {
  Buf b = {0};
  const char *start = in->p + 1, *stop = start;
  while (stop < in->end && *stop != '"' && *stop != '\\') stop++;
  if (stop < in->end && *stop == '"') return in->p = stop + 1, (Str){start, stop - start}; // as it is there
  for (in->p++; in->p < in->end && *in->p != '"'; in->p++) {
    if (*in->p != '\\') { add_char(&b, *in->p); continue; }
    char c = *++in->p;
    static const char NAMES[] = "\"\\/bfnrt", MEANT[] = "\"\\/\b\f\n\r\t";
    const char *name = c ? strchr(NAMES, c) : NULL;
    if (name) {
      add_char(&b, MEANT[name - NAMES]);
      continue;
    }
    unsigned code, second;
    if (c != 'u' || sscanf(in->p + 1, "%4x", &code) != 1) json_fail(in);
    in->p += 4;
    if (code >= 0xD800 && code < 0xDC00 && sscanf(in->p + 1, "\\u%4x", &second) == 1) {
      code = 0x10000 + ((code - 0xD800) << 10) + (second - 0xDC00);
      in->p += 6;
    }
    char u[4];
    int n = 0;
    if (code < 0x80) u[n++] = code;
    else if (code < 0x800) u[n++] = 0xC0 | code >> 6;
    else if (code < 0x10000) u[n++] = 0xE0 | code >> 12, u[n++] = 0x80 | (code >> 6 & 63);
    else u[n++] = 0xF0 | code >> 18, u[n++] = 0x80 | (code >> 12 & 63), u[n++] = 0x80 | (code >> 6 & 63);
    if (code >= 0x80) u[n++] = 0x80 | (code & 63);
    add(&b, (Str){u, n});
  }
  if (in->p >= in->end) json_fail(in);
  in->p++;
  return as_str(b);
}

static size_t place_of_name(const Json *json, Str key) {
  size_t i = hash(key) & (json->room - 1);
  while (json->index[i] && !same(json->index[i]->key, key)) i = (i + 1) & (json->room - 1);
  return i;
}

static Json *json_value(JsonIn *in, int depth) {
  Json *json = alloc(sizeof(Json));
  json_space(in);
  if (in->p >= in->end || depth > 100) json_fail(in);
  char c = json->type = *in->p;
  if (c == '"') {
    json->text = json_string(in);
  } else if (c == '{' || c == '[') {
    char close = c == '{' ? '}' : ']';
    Json **last = &json->child;
    size_t count = 0;
    in->p++;
    for (json_space(in); *in->p != close; json_space(in)) {
      Str key = {0};
      if (json->child) {
        if (*in->p++ != ',') json_fail(in);
        json_space(in);
      }
      if (c == '{') {
        if (*in->p != '"') json_fail(in);
        key = json_string(in);
        json_space(in);
        if (*in->p++ != ':') json_fail(in);
      }
      *last = json_value(in, depth + 1);
      (*last)->key = key;
      last = &(*last)->next;
      count++;
    }
    in->p++;
    if (c == '{' && count > 16) {
      for (json->room = 64; json->room < count * 2;) json->room *= 2;
      json->index = alloc(json->room * sizeof(Json *));
      for (Json *j = json->child; j; j = j->next) {
        size_t place = place_of_name(json, j->key);
        if (!json->index[place]) json->index[place] = j;
      }
    }
  } else {
    const char *start = in->p;
    while (in->p < in->end && (*in->p == '-' || *in->p == '+' || *in->p == '.' || (*in->p >= '0' && *in->p <= '9') ||
                               (*in->p >= 'A' && *in->p <= 'z'))) in->p++;
    if (in->p == start) json_fail(in);
    json->type = 'x';
    json->text = (Str){start, in->p - start};
  }
  return json;
}

static Json *read_json(const char *path) { // NULL: there is none
  Buf b = {0};
  if (!read_into(&b, path, 16)) return NULL;
  JsonIn in = {b.p, b.p + b.n, path};
  Json *json = json_value(&in, 0);
  json_space(&in);
  if (in.p < in.end) json_fail(&in);
  return json;
}

static Json *get(Json *json, Str key) {
  if (!json || (json->type != '{' && json->type != '[')) return NULL;
  if (json->type == '{') {
    if (json->index) return json->index[place_of_name(json, key)];
    for (Json *c = json->child; c; c = c->next) if (same(c->key, key)) return c;
    return NULL;
  }
  char *end;
  long at = strtol(zero_ended(key), &end, 10);
  if (*end || !key.n) return NULL;
  Json *c = json->child;
  while (c && at--) c = c->next;
  return c;
}
static Json *get_path(Json *json, Str path) { // `about.paragraphs.0`
  while (json) {
    const char *dot = memchr(path.p, '.', path.n);
    if (!dot) return get(json, path);
    json = get(json, (Str){path.p, dot - path.p});
    path = from(path, dot + 1 - path.p);
  }
  return NULL;
}
static int is_text(Json *json) { return json && json->type == '"'; }
static int is(Json *json, const char *word) { return json && json->type == 'x' && same(json->text, str(word)); }
// The text, or the one for this language in `{ "en": …, "fr": … }`
static Str text_for(Json *json, Str locale) {
  if (json && json->type == '{') json = get(json, locale) ? get(json, locale) : get(json, S("default"));
  return is_text(json) ? json->text : (Str){0};
}
