// docs.h: what documentation needs besides its pages: notes in Markdown, the
// navigation around a page, its table of contents, and what a search reads.
#pragma once

// ---- Notes
//
//   !!! warning "Title"        ??? question "Title"        > [!NOTE]
//       text                       text, when it is opened    > text
//
// The first two as in MkDocs and Zensical (`???+`: open at first), the third as on
// GitHub and GitLab. They become HTML around the text, which stays Markdown.

typedef struct { size_t indent; const char *end; } Note;

static size_t indent_of(Str line) {
  size_t n = 0;
  while (n < line.n && line.p[n] == ' ') n++;
  return n;
}
static void start_note(Buf *out, Str before, int opens, int is_open, Str kind, Str title) {
  add_char(out, '\n'), add(out, before);
  add(out, opens ? S("<details class=\"admonition ") : S("<div class=\"admonition "));
  for (size_t i = 0; i < kind.n; i++) add_char(out, kind.p[i] >= 'A' && kind.p[i] <= 'Z' ? kind.p[i] + 32 : kind.p[i]);
  add(out, is_open ? S("\" open>\n") : S("\">\n"));
  if (title.n || opens) {
    add(out, before), add(out, opens ? S("<summary>") : S("<p class=\"admonition-title\">"));
    add_escaped(out, title);
    add(out, opens ? S("</summary>\n") : S("</p>\n"));
  }
  add_char(out, '\n');
}
static Str named(Str kind) { // WARNING or warning => Warning
  char *s = zero_ended(kind);
  for (size_t i = 0; i < kind.n; i++) if (letter(s[i])) s[i] = i ? s[i] | 32 : s[i] & ~32;
  return (Str){s, kind.n};
}

// `!!! kind "Title"`, after its indent
static int is_note(Str line, int *opens, int *is_open, Str *kind, Str *title) {
  *opens = starts(line, S("???"));
  if (!*opens && !starts(line, S("!!!"))) return 0;
  line = from(line, 3);
  *is_open = *opens && starts(line, S("+"));
  if (*is_open) line = from(line, 1);
  if (!line.n || *line.p != ' ') return 0;
  line = trim(line);
  size_t n = 0;
  while (n < line.n && (letter(line.p[n]) || line.p[n] == '-')) n++;
  if (!n) return 0;
  *kind = (Str){line.p, n}, *title = named(*kind);
  line = trim(from(line, n));
  if (!line.n) return 1;
  if (line.n < 2 || *line.p != '"' || line.p[line.n - 1] != '"') return 0;
  *title = (Str){line.p + 1, line.n - 2};
  return 1;
}
static int is_alert(Str line, Str *kind) { // `[!NOTE]`, after the `>`
  line = trim(line);
  if (line.n < 4 || !starts(line, S("[!")) || line.p[line.n - 1] != ']') return 0;
  *kind = (Str){line.p + 2, line.n - 3};
  const char *kinds[] = {"NOTE", "TIP", "IMPORTANT", "WARNING", "CAUTION"};
  for (size_t i = 0; i < 5; i++) if (kind->n == strlen(kinds[i]) && !strncasecmp(kind->p, kinds[i], kind->n)) return 1;
  return 0;
}

// The text with its notes as HTML; the same text when it has none
static Str with_notes(Str source, Buf *out) {
  if (!find_text(source.p, source.n, "!!! ", 4) && !find_text(source.p, source.n, "???", 3) && !find_text(source.p, source.n, "> [!", 4)) return source;
  enum { DEEPEST = 16 };
  Note open[DEEPEST];
  int depth = 0, in_alert = 0, found = 0;
  char fence = 0;
  size_t fence_size = 0;
  out->n = 0;
  for (Str rest = source; rest.n;) {
    Str line = next_line(&rest);
    size_t indent = indent_of(line);
    int is_blank = !trim(line).n;
    if (in_alert) {
      if (indent < 4 && indent < line.n && line.p[indent] == '>') {
        line = from(line, indent + 1);
        if (line.n && *line.p == ' ') line = from(line, 1);
        add(out, line), add_char(out, '\n');
        continue;
      }
      in_alert = 0;
      add(out, S("\n</div>\n\n"));
    }
    while (depth && !is_blank && !fence && indent < open[depth - 1].indent) {
      depth--;
      add_char(out, '\n');
      for (size_t i = 0; i + 4 * depth + 4 < open[depth].indent; i++) add_char(out, ' ');
      add(out, str(open[depth].end)), add(out, S("\n\n"));
    }
    line = from(line, indent < 4 * (size_t)depth ? indent : 4 * (size_t)depth); // each note has its text 4 further in
    indent = indent_of(line);
    Str text = from(line, indent);
    size_t ticks = 0;
    while (ticks < text.n && text.p[ticks] == *text.p) ticks++;
    if (fence) {
      if (text.n && *text.p == fence && ticks >= fence_size && !trim(from(text, ticks)).n) fence = 0;
    } else if (ticks >= 3 && (*text.p == '`' || *text.p == '~')) {
      fence = *text.p, fence_size = ticks;
    } else {
      int opens, is_open;
      Str kind, title, before = {line.p, indent};
      if (depth < DEEPEST && is_note(text, &opens, &is_open, &kind, &title)) {
        start_note(out, before, opens, is_open, kind, title);
        open[depth] = (Note){indent + 4 * depth + 4, opens ? "</details>" : "</div>"};
        depth++, found = 1;
        continue;
      }
      if (indent < 4 && text.n && *text.p == '>' && !depth && is_alert(from(text, 1), &kind)) {
        start_note(out, S(""), 0, 0, kind, named(kind));
        in_alert = found = 1;
        continue;
      }
    }
    add(out, line), add_char(out, '\n');
  }
  if (!found) return source;
  if (in_alert) add(out, S("\n</div>\n"));
  while (depth) {
    depth--;
    add_char(out, '\n');
    for (size_t i = 0; i + 4 * depth + 4 < open[depth].indent; i++) add_char(out, ' ');
    add(out, str(open[depth].end)), add_char(out, '\n');
  }
  reserve(out, MD_SLACK);
  return as_str(*out);
}

// ---- The navigation: routes.config.json, with `section` and `pages` in it

static int in_menu(Page *page, int l) { return !page->hidden && page->path[l].n && page->file[l].n; }
static Page *neighbour(Page *page, int l, int step) {
  if (!in_menu(page, l)) return NULL;
  for (page += step; page >= pages && page < pages + page_count; page += step) if (in_menu(page, l)) return page;
  return NULL;
}
static const char *const NAV[] = {"tab", "section", "group", "title", "previous.path", "previous.title", "next.path", "next.title"};
static Str nav_value(Str name, Page *page, int l) {
  Page *other = starts(name, S("previous.")) ? neighbour(page, l, -1) : starts(name, S("next.")) ? neighbour(page, l, 1) : page;
  if (!other) return S("");
  if (ends(name, S("path"))) return address(other, l);
  if (ends(name, S("title"))) return other->title[l];
  if (page->hidden) return S("");
  if (same(name, S("group"))) return page->group[l];
  return page->section[l].n || same(name, S("section")) ? page->section[l] : page->title[l];
}

// ---- Headings

typedef struct { int level; Str id, text; size_t at, after; } Heading;
static int next_heading(Str html, size_t at, Heading *h) { // that has an id
  while (at < html.n) {
    const char *p = find_text(html.p + at, html.n - at, "<h", 2);
    if (!p) return 0;
    at = p - html.p;
    Str rest = from(html, at);
    at += 2;
    if (rest.n < 10 || rest.p[2] < '1' || rest.p[2] > '6' || !starts(from(rest, 3), S(" id=\""))) continue;
    h->level = rest.p[2] - '0';
    Str id = from(rest, 8);
    const char *quote = memchr(id.p, '"', id.n), *open = quote ? memchr(quote, '>', rest.p + rest.n - quote) : NULL;
    const char close[] = {'<', '/', 'h', rest.p[2], '>'}, *end = open ? find_text(open, rest.p + rest.n - open, close, 5) : NULL;
    if (!end) return 0;
    *h = (Heading){h->level, {id.p, quote - id.p}, {open + 1, end - open - 1}, rest.p - html.p, end + 5 - html.p};
    return 1;
  }
  return 0;
}

// Without its links: it is in one
static void add_heading_text(Buf *out, Str text) {
  while (text.n) {
    const char *p = memchr(text.p, '<', text.n);
    Str before = {text.p, p ? (size_t)(p - text.p) : text.n};
    add(out, before), text = from(text, before.n);
    if (!text.n) return;
    const char *end = memchr(text.p, '>', text.n);
    Str tag = {text.p, end ? (size_t)(end + 1 - text.p) : text.n};
    if (!starts(tag, S("<a ")) && !starts(tag, S("<a>")) && !starts(tag, S("</a"))) add(out, tag);
    text = from(text, tag.n);
  }
}

// Lists in lists, of all headings but the title
static void make_toc(Str html, Buf *out) {
  int levels[6], depth = 0, first = 1;
  out->n = 0;
  Heading h;
  for (size_t at = 0; next_heading(html, at, &h); at = h.after) {
    int is_title = first && h.level == 1;
    first = 0;
    if (is_title) continue;
    if (!depth || levels[depth - 1] < h.level) {
      add(out, S("<ul>"));
      levels[depth++] = h.level;
    } else {
      add(out, S("</li>"));
      while (depth > 1 && levels[depth - 2] >= h.level) add(out, S("</ul></li>")), depth--;
      levels[depth - 1] = h.level; // from h4 back to h3, with no h3 before: the same list
    }
    add(out, S("<li><a href=\"#")), add(out, h.id), add(out, S("\">"));
    add_heading_text(out, trim(h.text));
    add(out, S("</a>"));
  }
  while (depth--) add(out, S("</li></ul>"));
}

// ---- Search: dist/search-en.json has each Markdown page, in parts that start at
// a heading. Each page is a line of it, which the next build takes over when the
// page did not change.

static int makes_search;
static Str *search_lines; // by page and language: those that were made now

static void add_json_text(Buf *b, Str s);
// As one number, of names of 8 letters or less
#define NAME(a, b, c, d, e, f) ((uint64_t)(a) | (uint64_t)(b) << 8 | (uint64_t)(c) << 16 | (uint64_t)(d) << 24 | (uint64_t)(e) << 32 | (uint64_t)(f) << 40)
static int is_around_words(Str tag) { // `<b>`, `</b>`: what is next to it is the same word
  if (starts(tag, S("/"))) tag = from(tag, 1);
  uint64_t name = 0;
  for (size_t n = 0; n < tag.n && letter(tag.p[n]); n++) {
    if (n == 6) return 0;
    name |= (uint64_t)(unsigned char)tag.p[n] << (8 * n);
  }
  switch (name) {
    case NAME('s', 'p', 'a', 'n', 0, 0): case NAME('a', 0, 0, 0, 0, 0): case NAME('c', 'o', 'd', 'e', 0, 0): case NAME('e', 'm', 0, 0, 0, 0):
    case NAME('s', 't', 'r', 'o', 'n', 'g'): case NAME('d', 'e', 'l', 0, 0, 0): case NAME('b', 0, 0, 0, 0, 0): case NAME('i', 0, 0, 0, 0, 0):
    case NAME('k', 'b', 'd', 0, 0, 0): case NAME('s', 'u', 'b', 0, 0, 0): case NAME('s', 'u', 'p', 0, 0, 0): case NAME('m', 'a', 'r', 'k', 0, 0):
    case NAME('a', 'b', 'b', 'r', 0, 0): return 1;
  }
  return 0;
}
#undef NAME

// Copies until what JSON or HTML writes in another way, or a second space; 16
// characters at a time. Returns how many.
static size_t copy_plain(char *to, const char *p, size_t n) {
  size_t i = 0;
#ifndef __TINYC__
  typedef uint8_t Bytes __attribute__((vector_size(16)));
  typedef uint64_t Halves __attribute__((vector_size(16)));
  for (; i + 17 <= n; i += 16) {
    Bytes b, next;
    memcpy(&b, p + i, 16), memcpy(&next, p + i + 1, 16), memcpy(to + i, &b, 16);
    Halves found = (Halves)((b == '<') | (b == '&') | (b == '"') | (b == '\\') | (b < 32) | ((b == ' ') & (next == ' ')));
    if (found[0]) return i + __builtin_ctzll(found[0]) / 8;
    if (found[1]) return i + 8 + __builtin_ctzll(found[1]) / 8;
  }
#endif
  for (; i < n; i++) {
    unsigned char c = p[i];
    if (c == '<' || c == '&' || c == '"' || c == '\\' || c < 32 || (c == ' ' && i + 1 < n && p[i + 1] == ' ')) break;
    to[i] = c;
  }
  return i;
}

// The text of some HTML, as JSON, with one space between words
static void add_search_text(Buf *out, Str html) {
  reserve(out, 2 * html.n + 32); // `"` is two characters
  char *to = out->p + out->n, *start = to + 1;
  *to++ = '"';
  for (size_t i = 0; i < html.n;) {
    if (html.p[i] == ' ' && (to == start || to[-1] == ' ')) { i++; continue; }
    size_t n = copy_plain(to, html.p + i, html.n - i);
    to += n, i += n;
    if (i == html.n) break;
    unsigned char c = html.p[i++];
    if (c == '<') {
      size_t end = i, most = html.n - i > 24 ? i + 24 : html.n; // most are short
      while (end < most && html.p[end] != '>') end++;
      if (end == most && end < html.n) {
        const char *at = memchr(html.p + end, '>', html.n - end);
        end = at ? (size_t)(at - html.p) : html.n;
      }
      Str tag = {html.p + i, end - i};
      i = end + (end < html.n);
      if (is_around_words(tag)) continue;
      c = ' ';
    } else if (c == '&') {
      static const struct { const char *name; char is; } names[] = {{"lt;", '<'}, {"gt;", '>'}, {"amp;", '&'}, {"quot;", '"'}, {"#39;", '\''}};
      for (size_t k = 0; k < 5; k++) if (starts(from(html, i), str(names[k].name))) { c = names[k].is, i += strlen(names[k].name); break; }
    }
    if (c <= ' ') {
      if (to > start && to[-1] != ' ') *to++ = ' ';
    } else {
      if (c == '"' || c == '\\') *to++ = '\\';
      *to++ = c;
    }
  }
  if (to > start && to[-1] == ' ') to--;
  *to++ = '"';
  out->n = to - out->p;
}
static void add_search_start(Buf *out, Page *page, int l) {
  add(out, S("{\"path\":")), add_json_text(out, address(page, l)), add_char(out, ',');
}
static void make_search_line(Page *page, int l, Str title, Str html) {
  static PER_THREAD Buf b;
  b.n = 0;
  add_search_start(&b, page, l);
  add(&b, S("\"title\":")), add_json_text(&b, page->title[l].n ? page->title[l] : title);
  if (page->section[l].n) add(&b, S(",\"section\":")), add_json_text(&b, page->section[l]);
  if (page->group[l].n) add(&b, S(",\"group\":")), add_json_text(&b, page->group[l]);
  add(&b, S(",\"parts\":["));
  Heading h = {0}, next;
  for (size_t at = 0;;) { // id, heading, text
    int more = next_heading(html, at, &next);
    Str text = from((Str){html.p, more ? next.at : html.n}, at);
    if (at || trim(text).n) {
      add(&b, b.p[b.n - 1] == '[' ? S("[") : S(",["));
      add_json_text(&b, h.id), add_char(&b, ','), add_search_text(&b, h.text), add_char(&b, ','), add_search_text(&b, text), add_char(&b, ']');
    }
    if (!more) break;
    h = next, at = h.after;
  }
  add(&b, S("]}"));
  search_lines[(page - pages) * locale_count + l] = (Str){memcpy(alloc(b.n), b.p, b.n), b.n};
}

static const char *search_file(int l) { return text("dist/search-%.*s.json", ARG(locales[l])).p; }
static void prepare_search(void) {
  makes_search = is_on(settings, "search");
  for (int l = 0; l < locale_count; l++) {
    if (!makes_search) unlink(search_file(l));
    else if (!modified(search_file(l))) remake = state_changed = 1;
  }
  if (makes_search) search_lines = alloc((page_count * locale_count + 1) * sizeof(Str));
}

// The lines are written from where they are, and neighbours in the old file as one
static void write_search(void) {
  struct iovec *parts = alloc((2 * page_count + 2) * sizeof(*parts));
  for (int l = 0; l < locale_count; l++) {
    Buf old = {0};
    read_into(&old, search_file(l), 0);
    Str rest = as_str(old);
    next_line(&rest);
    int count = 0, is_lost = 0, is_new = !old.n;
    size_t size = 1;
    parts[count++] = (struct iovec){"[", 1};
    for (size_t i = 0; i < page_count; i++) {
      Page *page = &pages[i];
      if (!page->file[l].n || !page->path[l].n || !page->markdown[l]) continue;
      Str line = search_lines[i * locale_count + l];
      if (line.p) {
        is_new |= !starts(rest, line);
        if (starts(rest, line)) next_line(&rest);
      } else { // as it was: the lines are in the order of the pages
        static Buf start;
        start.n = 0;
        add_search_start(&start, page, l);
        do line = next_line(&rest), is_new |= !starts(line, as_str(start)); while (rest.n && !starts(line, as_str(start)));
        if (!starts(line, as_str(start))) { is_lost = 1; break; } // someone changed the file
        if (line.p[line.n - 1] == ',') line.n--;
      }
      struct iovec *last = &parts[count - 1], *before = last - 1;
      int is_first = count == 1;
      size += line.n + (is_first ? 1 : 2);
      // `last` is the comma after the one before
      if (!is_first && (char *)before->iov_base + before->iov_len + 2 == line.p) {
        before->iov_len += 2 + line.n;
        continue;
      }
      if (is_first) *last = (struct iovec){"[\n", 2};
      parts[count++] = (struct iovec){(char *)line.p, line.n};
      parts[count++] = (struct iovec){",\n", 2};
    }
    if (count > 1) count--;
    parts[count++] = (struct iovec){"\n]\n", 3}, size += 3;
    if (is_lost) unlink(search_file(l)), puts("the search index was changed by something else: run this again");
    else if (is_new || size != old.n) write_parts(search_file(l), parts, count, size);
    free(old.p);
  }
}
