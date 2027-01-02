// linked.h: of the images and documents next to pages, only those go online that
// a page shows or links to. What another left there by accident stays private.
// Included by plumelet.c, after pictures.h.
//
// Their paths have a hash, so who wants one has its path from here: each page is
// searched for these paths once it is made. LINKED keeps what was found, for the
// pages that the next build does not make again:
//
//   - a/draft.pdf                            no page has it
//
//   dist/en/a.html\t2fe0d4bf.webp\t…         a page, and the ends of the paths in it
#define LINKED ".plumelet/linked"

static List linked_lines; // of what this build made
static pthread_mutex_t linked_lock = PTHREAD_MUTEX_INITIALIZER;

// `2fe0d4bf.webp`, where this starts with `.2fe0d4bf.webp`; or nothing
static Str hashed_end(Str s) {
  size_t n = 1;
  if (s.n < 11 || *s.p != '.') return S("");
  while (n < 9 && ((s.p[n] >= '0' && s.p[n] <= '9') || (s.p[n] >= 'a' && s.p[n] <= 'f'))) n++;
  if (n < 9 || s.p[n++] != '.') return S("");
  while (n < s.n && (letter(s.p[n]) || (s.p[n] >= '0' && s.p[n] <= '9'))) n++;
  return (Str){s.p + 1, n - 1};
}
static Str end_of_path(Str path) { // of a picture, which has one
  const char *dot = memrchr(path.p, '.', path.n);
  return dot && dot - path.p >= 9 ? hashed_end(from(path, dot - path.p - 9)) : S("");
}

static void find_linked(Str output, Str html) {
  if (!beside_pages.count) return;
  Buf line = {0};
  add(&line, output);
  Str folder = S("/assets/images/");
  for (const char *at; html.n && (at = find_text(html.p, html.n, folder.p, folder.n));) {
    html = from(html, at + folder.n - html.p);
    for (size_t i = 0; i < html.n && !strchr("\"<>", html.p[i]); i++) {
      Str end = html.p[i] == '.' ? hashed_end(from(html, i)) : S("");
      if (!end.n) continue;
      Str as = GLUE(S("\t"), end, S("\t"));
      add_char(&line, '\t'); // for the last one
      if (!find_text(line.p, line.n, as.p, as.n)) add(&line, end);
      else line.n--;
      break;
    }
  }
  pthread_mutex_lock(&linked_lock);
  push(&linked_lines, as_str(line));
  pthread_mutex_unlock(&linked_lock);
}

static int is_elsewhere(Str path) { // the same file is in src/assets/images too
  for (size_t i = 0; i < picture_count; i++) {
    if (!starts(pictures[i].name, S(BESIDE)) && is_version(&pictures[i], path)) return 1;
  }
  return 0;
}

static Names linked_ends;
static void publish_one(void *unused, size_t i) {
  (void)unused;
  Picture *p = &pictures[i];
  if (!starts(p->name, S(BESIDE))) return;
  for (int k = 0; k < VERSIONS; k++) {
    Str path = version_of(p, k);
    if (!path.n) continue;
    const char *output = text("dist%.*s", ARG(path)).p;
    int is_there = modified(output) != 0;
    int is_for_none = !k && is_only_webp(p) && p->webp.n; // its path is that of the same image with another name
    if (!is_for_none && found_in(&linked_ends, end_of_path(path)) >= 0) {
      p->is_linked = 1;
      if (is_there) continue;
      Buf b = {0};
      read_picture(p, k, &b);
      write_file(output, as_str(b));
      free(b.p);
    } else if (is_there && !is_elsewhere(path)) {
      unlink(output);
    }
  }
}

// Once all pages are made, and before STATE says so
static void publish_linked(void) {
  if (!beside_pages.count) { unlink(LINKED); return; }
  Buf old = {0};
  read_into(&old, LINKED, 0);
  Str rest = as_str(old);
  while (rest.n && next_line(&rest).n); // the files that no page had
  if (!make_all && !remake) { // the pages that stayed
    Names made = {0};
    for (size_t i = 0; i < linked_lines.count; i++) {
      Str line = linked_lines.items[i];
      const char *tab = memchr(line.p, '\t', line.n);
      add_name(&made, tab ? (Str){line.p, tab - line.p} : line);
    }
    while (rest.n) {
      Str line = next_line(&rest);
      const char *tab = memchr(line.p, '\t', line.n);
      if (tab && found_in(&made, (Str){line.p, tab - line.p}) < 0) push(&linked_lines, line);
    }
  }
  sort_texts(&linked_lines);
  Buf lines = {0};
  for (size_t i = 0; i < linked_lines.count; i++) {
    Str line = linked_lines.items[i];
    const char *tab = memchr(line.p, '\t', line.n);
    if (!tab) continue;
    add(&lines, line), add_char(&lines, '\n');
    for (line = from(line, tab + 1 - line.p); line.n;) {
      tab = memchr(line.p, '\t', line.n);
      Str end = {line.p, tab ? (size_t)(tab - line.p) : line.n};
      line = from(line, end.n + (tab != NULL));
      if (end.n && found_in(&linked_ends, end) < 0) add_name(&linked_ends, end);
    }
  }
  in_parallel(picture_count, 4, publish_one, NULL);

  Buf now = {0}, names = {0};
  size_t count = 0;
  for (size_t i = 0; i < picture_count; i++) {
    if (!starts(pictures[i].name, S(BESIDE)) || pictures[i].is_linked) continue;
    Str name = from(pictures[i].name, strlen(BESIDE));
    add(&now, S("- ")), add(&now, name), add_char(&now, '\n');
    if (count++ < 5) add(&names, names.n ? S(", ") : S("")), add(&names, name);
  }
  add_char(&now, '\n');
  if (count && !starts(as_str(old), as_str(now))) {
    printf("%zu file%s next to pages %s offline, as no page links to %s: %.*s%s\n", count, count > 1 ? "s" : "", count > 1 ? "stay" : "stays",
           count > 1 ? "them" : "it", ARG(names), count > 5 ? ", …" : "");
  }
  add(&now, as_str(lines));
  if (!same(as_str(now), as_str(old))) write_file(LINKED, as_str(now));
}
