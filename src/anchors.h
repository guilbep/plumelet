// anchors.h: links to a heading, `page.md#install`, that is not there. Included by
// plumelet.c, after linked.h.
//
// A page is looked at once all are made, and only when a link leads into it. ANCHORS
// keeps those of all pages, for the ones that the next build does not make again:
// what they lead to may have changed.
//
//   dist/en/a.html\tdist/en/b.html\tinstall\t../b.md#install      from, to, heading, as written
#define ANCHORS ".plumelet/anchors"

static int is_checked(Str id) { // `#:~:text=`, `#/a` and `#tab=2` are for the browser, or a script
  return id.n && !(id.n == 3 && !strncasecmp(id.p, "top", 3)) && !memchr(id.p, '/', id.n) && !memchr(id.p, '=', id.n) &&
         !memchr(id.p, '\t', id.n) && !memchr(id.p, '\n', id.n);
}
static void add_anchor(Worker *w, size_t to, Str id, Str written) {
  id = decoded(id);
  if (!making || !is_checked(id) || memchr(written.p, '\t', written.n) || memchr(written.p, '\n', written.n)) return;
  if (w->anchor_count == w->anchor_room) w->anchors = realloc(w->anchors, (w->anchor_room = w->anchor_room * 2 + 16) * sizeof(Anchor));
  w->anchors[w->anchor_count++] = (Anchor){making - 1, to, id, text("%.*s", ARG(written)), 0};
}

static int by_target(const void *a, const void *b) {
  const Anchor *x = a, *y = b;
  if (x->to != y->to) return x->to < y->to ? -1 : 1;
  int order = compare(x->id, y->id);
  if (!order) order = (x->from > y->from) - (x->from < y->from);
  return order ? order : compare(x->written, y->written); // or chance says which of two is told
}

static Anchor *anchors;
static size_t anchor_count, *targets, target_count; // targets: where those of a page start

// All `id="…"` of a page, and `name="…"`
static void find_targets(void *unused, size_t t) {
  (void)unused;
  Anchor *first = &anchors[targets[t]], *end = first;
  while (end < anchors + anchor_count && end->to == first->to) end++;
  Buf page = {0};
  if (!read_into(&page, outputs[first->to].p, 0)) return; // told otherwise
  for (int k = 0; k < 2; k++) {
    Str rest = as_str(page), name = k ? S(" name=") : S(" id=");
    for (const char *at; rest.n && (at = find_text(rest.p, rest.n, name.p, name.n));) {
      rest = from(rest, at + name.n - rest.p);
      size_t n = 0;
      char quote = rest.n && (*rest.p == '"' || *rest.p == '\'') ? *rest.p : 0;
      if (quote) rest = from(rest, 1);
      while (n < rest.n && (quote ? rest.p[n] != quote : !blank(rest.p[n]) && rest.p[n] != '>')) n++;
      Str id = {rest.p, n};
      if (memchr(id.p, '&', n)) id = replace_all(id, S("&amp;"), S("&"));
      size_t low = 0, high = end - first;
      while (low < high) {
        size_t middle = (low + high) / 2;
        if (compare(first[middle].id, id) < 0) low = middle + 1;
        else high = middle;
      }
      for (Anchor *a = first + low; a < end && same(a->id, id); a++) a->is_there = 1;
      rest = from(rest, n);
    }
  }
  free(page.p);
}

static Str next_part(Str *line) {
  const char *tab = memchr(line->p, '\t', line->n);
  Str part = {line->p, tab ? (size_t)(tab - line->p) : line->n};
  *line = from(*line, part.n + (tab != NULL));
  return part;
}

static void check_anchors(Worker *workers, int count, List *problems) {
  size_t each = page_count * locale_count, made = 0;
  for (int w = 0; w < count; w++) made += workers[w].made, anchor_count += workers[w].anchor_count;
  if (!made) return;
  Buf old = {0};
  if (!make_all && !remake) read_into(&old, ANCHORS, 0);
  Str rest = as_str(old);
  size_t room = anchor_count;
  for (size_t i = 0; i < rest.n; i++) room += rest.p[i] == '\n';
  if (!room) { unlink(ANCHORS); return; }
  anchors = alloc((room + 1) * sizeof(Anchor)), anchor_count = 0;
  for (int w = 0; w < count; w++) {
    if (workers[w].anchor_count) memcpy(anchors + anchor_count, workers[w].anchors, workers[w].anchor_count * sizeof(Anchor));
    anchor_count += workers[w].anchor_count;
  }
  Names names = {0};
  for (size_t i = 0; i < each && rest.n; i++) add_name(&names, outputs[i]);
  while (rest.n) { // the pages that stayed
    Str line = next_line(&rest);
    int from_at = found_in(&names, next_part(&line)), to = found_in(&names, next_part(&line));
    if (from_at < 0 || to < 0 || made_now[from_at] || !outputs[from_at].n || !outputs[to].n) continue;
    Str id = next_part(&line);
    anchors[anchor_count++] = (Anchor){from_at, to, id, line, !made_now[to]}; // it was there, and is
  }
  if (anchor_count) qsort(anchors, anchor_count, sizeof(Anchor), by_target);
  targets = alloc((anchor_count + 1) * sizeof(size_t));
  for (size_t i = 0; i < anchor_count;) {
    size_t first = i;
    int is_new = 0;
    for (; i < anchor_count && anchors[i].to == anchors[first].to; i++) is_new |= !anchors[i].is_there;
    if (is_new) targets[target_count++] = first;
  }
  if (target_count) in_parallel(target_count, 8, find_targets, NULL);

  Buf lines = {0};
  for (size_t i = 0; i < anchor_count;) {
    Anchor *a = &anchors[i];
    int more = 0;
    Str file = pages[a->from / locale_count].file[a->from % locale_count], last = file;
    for (; i < anchor_count && anchors[i].to == a->to && same(anchors[i].id, a->id); i++) {
      Anchor *b = &anchors[i];
      if (b == a || b[-1].from != b->from) { // the first of those in a page: that is the one that is told
        add(&lines, outputs[b->from]), add_char(&lines, '\t'), add(&lines, outputs[b->to]), add_char(&lines, '\t');
        add(&lines, b->id), add_char(&lines, '\t'), add(&lines, b->written), add_char(&lines, '\n');
      }
      if (a->is_there) continue;
      making = b->from + 1, mistake();
      Str its = pages[b->from / locale_count].file[b->from % locale_count];
      if (!same(its, last)) more++, last = its;
    }
    if (a->is_there) continue;
    Str others = more ? text(" and %d more", more) : S(""), path = pages[a->to / locale_count].path[a->to % locale_count];
    push(problems, text("%.*s has no #%.*s (written \"%.*s\"): linked from %.*s%.*s", ARG(path), ARG(a->id), ARG(a->written), ARG(file), ARG(others)));
  }
  if (!same(as_str(lines), as_str(old))) {
    if (lines.n) write_file(ANCHORS, as_str(lines));
    else unlink(ANCHORS);
  }
}

// `"allInMenu": true`: a page that routes.config.json does not have
static void check_menu(List *problems) {
  for (size_t i = 0; i < page_count; i++) {
    Page *page = &pages[i];
    if (page->is_listed || same(page->key, S("index")) || same(page->key, S("404"))) continue;
    for (int l = 0; l < locale_count; l++) {
      if (!page->file[l].n) continue;
      push(problems, text("src/pages/%.*s is in no menu: routes.config.json does not have it", ARG(page->file[l])));
      break;
    }
  }
}
