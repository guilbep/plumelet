// diagram.h: flowcharts of Mermaid as SVG, with `"diagrams": true` in site.json.
//
// Each node has a layer, by what it comes after. A link that passes layers has a
// bend in each, and its text is like a node. Then the nodes of a layer are put in an
// order where few links cross, and near what they are linked to. All is in whole
// numbers, for the same files on all machines. What this does not know returns 0, and
// stays code: for Mermaid in the browser, or a reader.
#pragma once
#include "base.h"
#include "html.h"
#include <limits.h>
#include <stdint.h>

enum { PX = 16, MOST_NODES = 250, MOST_GROUPS = 40, MOST_LINKS = 500, MOST_BENDS = 8000, LINE = 20 * PX, HEAD = 8 * PX };
typedef struct { Str fill, stroke, width, color, dash; } Paint;
typedef enum { BOX, ROUND, STADIUM, DOUBLE, CYLINDER, CIRCLE, DIAMOND, HEXAGON, LEAN_RIGHT, LEAN_LEFT, WIDE_BELOW, WIDE_ABOVE } Shape;
typedef enum { NODE, LABEL, BEND } Part;
typedef struct {
  Part kind;
  Shape shape;
  Str id, lines[12];
  int line_count, text_width;
  Paint look, own; // of its classes, then by `style`
  int width, height; // as it is seen
  int across, along; // the same, in the direction of the layers
  int layer, order, at, start; // `at`: its middle, across; `start`: along
  int group, has_shape;
  uint64_t named_in; // which groups
} Box;
typedef struct { // a subgraph
  Str id;
  Box title;
  int parent, rank, first, last; // layers
  int left, right, before, after; // its sides; and how far it goes before its first layer and after its last
} Group;
typedef struct {
  int from, to, steps;
  int turned; // against the layers
  char head, tail; // '>', 'x', 'o' or 0
  char line; // '-', '=' or '.'
  Str text;
  int label, first, count; // which bends, in `chain`
  int off_from, off_to;
  int from_group, to_group; // or -1
} Link;
typedef struct { int a, b, link; } Piece; // of a link, from a layer to the next
typedef struct { Str name; Paint look; } Class;
typedef struct Scrap { struct Scrap *next; } Scrap;
typedef struct {
  Scrap *scraps;
  Box *nodes;
  int node_count, seen, link_count, class_count, chain_count, layers;
  Link links[MOST_LINKS];
  Class classes[40];
  int *chain;
  Group groups[MOST_GROUPS];
  int group_count, open, names_groups; // `open`: the one that is being read, or -1; `names_groups`: some link does
  char direction; // D, U, R or L
} Diagram;

static void *scrap(Diagram *d, size_t size) { // zeroed, until the end of the diagram
  Scrap *s = calloc(1, sizeof(Scrap) * 2 + size);
  if (!s) fail("out of memory");
  s->next = d->scraps, d->scraps = s;
  return s + 2;
}

// ---- Reading

static int is_in(Diagram *d, int group, int outer);
static int next_code(Str *s) { // a character of UTF-8
  unsigned char c = *s->p;
  int size = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, code = c < 0x80 ? c : size == 1 ? 0 : c & (0xFF >> (size + 1));
  if ((size_t)size > s->n) size = s->n;
  for (int i = 1; i < size; i++) code = code << 6 | (s->p[i] & 0x3F);
  *s = from(*s, size);
  return code;
}
static int text_width(Str s) { // about: of the usual fonts without serifs, and a bit more
  static const unsigned char WIDTHS[] = { // in hundredths of the size, from the space on
    28, 28, 36, 56, 56, 89, 67, 19, 33, 33, 39, 58, 28, 33, 28, 28, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 28, 28, 58, 58, 58, 56,
    102, 67, 67, 72, 72, 67, 61, 78, 72, 28, 50, 67, 56, 83, 72, 78, 67, 78, 72, 67, 61, 72, 67, 94, 67, 67, 61, 28, 28, 28, 47, 56,
    33, 56, 56, 50, 56, 56, 28, 56, 56, 22, 22, 50, 22, 83, 56, 56, 56, 56, 33, 50, 28, 56, 50, 72, 50, 50, 50, 33, 26, 33, 58,
  };
  int width = 0;
  while (s.n) {
    int c = next_code(&s);
    if (c >= 32 && c < 127) width += WIDTHS[c - 32];
    else if (c == 0x200D || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x300 && c < 0x370)) continue;
    else width += c >= 0x1F000 ? 130 : c >= 0x2E80 ? 100 : 62;
  }
  return width * 14 * PX * 107 / 10000;
}

// The lines of a text, at most about 200 pixels wide. 0: it has more than text.
static int read_text(Box *node, Str s) {
  s = trim(s);
  if (s.n > 1 && *s.p == '"') {
    if (s.p[s.n - 1] != '"') return 0;
    s = trim((Str){s.p + 1, s.n - 2});
  } else {
    for (size_t i = 0; i < s.n; i++) if (strchr("[](){}|", s.p[i])) return 0;
  }
  node->line_count = node->text_width = 0;
  for (size_t i = 0; i < s.n; i++) {
    if (strchr("\"`\\\n", s.p[i]) || (unsigned char)s.p[i] < 32 || (s.p[i] == '$' && i + 1 < s.n && s.p[i + 1] == '$')) return 0;
    if (s.p[i] == ':' && i > 1 && !memcmp(s.p + i - 2, "fa", 2)) return 0; // an icon
    if (s.p[i] == ':' && i > 2 && !memcmp(s.p + i - 3, "fa", 2)) return 0;
    size_t to = i + 1;
    while (s.p[i] == '#' && to < s.n && (letter(s.p[to]) || (s.p[to] >= '0' && s.p[to] <= '9'))) to++;
    if (to > i + 1 && to < s.n && s.p[to] == ';') return 0; // `#quot;`
  }
  for (int more = 1; more;) {
    const char *tag = s.n ? memchr(s.p, '<', s.n) : NULL;
    Str part = {s.p, tag ? (size_t)(tag - s.p) : s.n};
    more = tag != NULL;
    if (tag) {
      s = from(s, part.n);
      static const char *const TAGS[] = {"<br>", "<br/>", "<br />"};
      int i = 0;
      while (i < 3 && (s.n < strlen(TAGS[i]) || strncasecmp(s.p, TAGS[i], strlen(TAGS[i])))) i++;
      if (i == 3) return 0;
      s = from(s, strlen(TAGS[i]));
    }
    part = trim(part);
    do { // words, as long as they fit
      size_t n = 0;
      for (size_t i = 1; i <= part.n; i++) {
        if (i < part.n && part.p[i] != ' ') continue;
        if (n && text_width((Str){part.p, i}) > 200 * PX) break;
        n = i;
      }
      if (node->line_count == 12) return 0;
      Str line = trim((Str){part.p, n});
      for (size_t i = 1; i < line.n; i++) if (blank(line.p[i]) && blank(line.p[i - 1])) return 0;
      int width = text_width(line);
      if (width > node->text_width) node->text_width = width;
      node->lines[node->line_count++] = line;
      part = trim(from(part, n));
    } while (part.n);
  }
  return 1;
}

static int is_id_char(char c) { return letter(c) || (c >= '0' && c <= '9') || c == '_' || (c & 0x80); }
static Str read_id(Str *s) {
  size_t n = 0;
  while (n < s->n && (is_id_char(s->p[n]) || (n && (s->p[n] == '-' || s->p[n] == '.') && n + 1 < s->n && is_id_char(s->p[n + 1]) && is_id_char(s->p[n - 1])))) n++;
  Str id = {s->p, n};
  *s = from(*s, n);
  return id;
}
static void skip_spaces(Str *s) { while (s->n && blank(*s->p)) *s = from(*s, 1); }
static int find_node(Diagram *d, Str id) {
  for (int i = 0; i < d->node_count; i++) if (same(d->nodes[i].id, id)) return i;
  return -1;
}

static int find_group(Diagram *d, Str id) {
  for (int i = 0; i < d->group_count; i++) if (same(d->groups[i].id, id)) return i;
  return -1;
}

// `fill:#fff,stroke:red`. Only what is known, as it goes into an attribute.
static int read_look(Str s, Paint *look) {
  s = trim(s);
  while (s.n) {
    size_t n = 0;
    while (n < s.n && s.p[n] != ',') n += s.p[n] == '(' && memchr(s.p + n, ')', s.n - n) ? (size_t)((const char *)memchr(s.p + n, ')', s.n - n) - s.p - n) : 1;
    if (n > s.n) return 0;
    Str rule = trim((Str){s.p, n});
    s = from(s, n < s.n ? n + 1 : n);
    const char *colon = rule.n ? memchr(rule.p, ':', rule.n) : NULL;
    if (!colon) return 0;
    Str name = trim((Str){rule.p, colon - rule.p}), value = trim(from(rule, colon + 1 - rule.p));
    for (size_t i = 0; i < value.n; i++) if (!is_id_char(value.p[i]) && !strchr("#(),.% -", value.p[i])) return 0;
    if (!value.n) return 0;
    if (same(name, S("fill"))) look->fill = value;
    else if (same(name, S("stroke"))) look->stroke = value;
    else if (same(name, S("stroke-width"))) look->width = value;
    else if (same(name, S("color"))) look->color = value;
    else if (same(name, S("stroke-dasharray"))) look->dash = value;
    else return 0;
  }
  return 1;
}
static void add_look(Paint *to, const Paint *more) {
  if (more->fill.n) to->fill = more->fill;
  if (more->stroke.n) to->stroke = more->stroke;
  if (more->width.n) to->width = more->width;
  if (more->color.n) to->color = more->color;
  if (more->dash.n) to->dash = more->dash;
}
static int add_class(Diagram *d, Box *node, Str name) { // they are defined later too: by name until the end
  for (int i = 0; i < d->class_count; i++) if (same(d->classes[i].name, name)) { add_look(&node->look, &d->classes[i].look); return 1; }
  return 0;
}

static int read_box(Diagram *d, Str *s) { // which; -1: not known
  static const struct { Str open, close; Shape shape; } SHAPES[] = {
    {{"([", 2}, {"])", 2}, STADIUM}, {{"[[", 2}, {"]]", 2}, DOUBLE}, {{"[(", 2}, {")]", 2}, CYLINDER}, {{"((", 2}, {"))", 2}, CIRCLE},
    {{"{{", 2}, {"}}", 2}, HEXAGON}, {{"[/", 2}, {"/]", 2}, LEAN_RIGHT}, {{"[\\", 2}, {"\\]", 2}, LEAN_LEFT}, {{"[/", 2}, {"\\]", 2}, WIDE_BELOW},
    {{"[\\", 2}, {"/]", 2}, WIDE_ABOVE}, {{"[", 1}, {"]", 1}, BOX}, {{"(", 1}, {")", 1}, ROUND}, {{"{", 1}, {"}", 1}, DIAMOND},
  };
  skip_spaces(s);
  Str id = read_id(s);
  if (!id.n || (id.n == 3 && !strncasecmp(id.p, "end", 3))) return -1;
  int at = find_node(d, id);
  if (at < 0) {
    if (d->node_count == MOST_NODES) return -1;
    at = d->node_count++;
    d->nodes[at].id = id;
    d->nodes[at].group = -1;
    if (!read_text(&d->nodes[at], id)) return -1;
  }
  Box *node = &d->nodes[at];
  if (d->open >= 0) node->named_in |= (uint64_t)1 << d->open;
  if (s->n && strchr("[({", *s->p)) {
    size_t i = 0;
    for (; i < sizeof(SHAPES) / sizeof(*SHAPES); i++) {
      if (!starts(*s, SHAPES[i].open)) continue;
      Str rest = from(*s, SHAPES[i].open.n);
      size_t quoted = 0;
      Str inner = rest;
      skip_spaces(&inner);
      if (inner.n && *inner.p == '"') {
        const char *quote = memchr(inner.p + 1, '"', inner.n - 1);
        if (!quote) return -1;
        quoted = quote + 1 - rest.p;
      }
      const char *close = find_text(rest.p + quoted, rest.n - quoted, SHAPES[i].close.p, SHAPES[i].close.n);
      if (!close || !read_text(node, (Str){rest.p, close - rest.p})) continue;
      node->shape = SHAPES[i].shape, node->has_shape = 1;
      *s = from(rest, close - rest.p + SHAPES[i].close.n);
      break;
    }
    if (i == sizeof(SHAPES) / sizeof(*SHAPES)) return -1;
  }
  if (starts(*s, S(":::"))) {
    *s = from(*s, 3);
    if (!add_class(d, node, read_id(s))) return -1;
  }
  return at;
}

// The line of a link: `-->`, `-- text -->`, `-.->`, `==>`…  0: none
static int read_line(Str *s, Link *link, int is_end) {
  Str at = *s;
  size_t n = 0;
  if (!at.n || !strchr("-=", *at.p)) return 0;
  char c = *at.p;
  int is_open = 0;
  link->line = c;
  if (at.n > 1 && c == '-' && at.p[1] == '.') {
    link->line = '.';
    for (n = 1; n < at.n && at.p[n] == '.';) n++;
    link->steps = n - 1;
    if (n < at.n && at.p[n] == '-') n++;
    else is_open = 1;
  } else {
    while (n < at.n && at.p[n] == c) n++;
    if (n < 2) return 0;
    link->steps = n - 1;
    is_open = n == 2;
  }
  at = from(at, n);
  link->head = 0;
  if (at.n && *at.p == '>') link->head = '>', is_open = 0;
  else if (at.n > 1 && (*at.p == 'x' || *at.p == 'o') && blank(at.p[1]) && !(is_open && link->line == '.')) link->head = *at.p, is_open = 0;
  else if (n > 2 && link->line != '.') link->steps--;
  if (link->head) at = from(at, 1);
  if (!is_open) { *s = at; return 1; }
  if (is_end) return 0;
  // The text comes first
  const char *end = at.n ? find_text(at.p, at.n, link->line == '.' ? ".-" : c == '-' ? "--" : "==", 2) : NULL;
  if (!end || end == at.p) return 0;
  link->text = trim((Str){at.p, end - at.p});
  at = from(at, end - at.p);
  if (link->line == '.') {
    size_t dots = 2;
    link->steps = 1;
    if (at.n > 2 && at.p[2] == '>') link->head = '>', dots++;
    *s = from(at, dots);
    return 1;
  }
  char line = link->line;
  if (!read_line(&at, link, 1) || link->line != line) return 0;
  *s = at;
  return 1;
}

static int read_boxes(Diagram *d, Str *s, int *which) { // `A & B`; how many
  int count = 0;
  for (;;) {
    if (count == 20 || (which[count++] = read_box(d, s)) < 0) return 0;
    Str after = *s;
    skip_spaces(&after);
    if (!after.n || *after.p != '&') return count;
    *s = from(after, 1);
  }
}

static int read_statement(Diagram *d, Str s) {
  Str word = s, rest;
  word = read_id(&word);
  rest = trim(from(s, word.n));
  if (rest.n && !strchr("-=<&[({:", *rest.p)) {
    Paint look = {{0}};
    Str names = rest;
    size_t n = 0;
    while (n < names.n && !blank(names.p[n])) n++;
    rest = trim(from(names, n)), names.n = n;
    if (same(word, S("classDef"))) return 1; // read already
    if (!same(word, S("style")) && !same(word, S("class"))) return 0;
    int is_style = same(word, S("style"));
    if (is_style && !read_look(rest, &look)) return 0;
    while (names.n) {
      Str id = read_id(&names);
      int at = find_node(d, id), g = find_group(d, id);
      if (at < 0 && g < 0) return 0;
      Box *box = g < 0 ? &d->nodes[at] : &d->groups[g].title;
      if (is_style) add_look(&box->own, &look);
      else if (!add_class(d, box, rest)) return 0;
      if (names.n && *names.p != ',') return 0;
      if (names.n) names = from(names, 1);
    }
    return 1;
  }
  int left[20], right[20], left_count = read_boxes(d, &s, left);
  if (!left_count) return 0;
  for (skip_spaces(&s); s.n; skip_spaces(&s)) {
    Link link = {.from_group = -1, .to_group = -1};
    if (*s.p == '<') link.tail = '>', s = from(s, 1);
    if (!read_line(&s, &link, 0)) return 0;
    skip_spaces(&s);
    if (s.n && *s.p == '|') {
      const char *end = memchr(s.p + 1, '|', s.n - 1);
      if (!end || link.text.n) return 0;
      link.text = (Str){s.p + 1, end - s.p - 1};
      s = from(s, end + 1 - s.p);
    }
    int right_count = read_boxes(d, &s, right);
    if (!right_count) return 0;
    for (int i = 0; i < left_count; i++) {
      for (int k = 0; k < right_count; k++) {
        if (d->link_count == MOST_LINKS || left[i] == right[k]) return 0;
        link.from = left[i], link.to = right[k];
        d->links[d->link_count++] = link;
      }
    }
    memcpy(left, right, sizeof(left)), left_count = right_count;
  }
  return 1;
}

static Str next_statement(Str *s) { // up to `;` or the end of the line, and no comment
  for (;;) {
    size_t n = 0;
    int quoted = 0;
    skip_spaces(s);
    int is_comment = starts(*s, S("%%"));
    for (; n < s->n && s->p[n] != '\n' && (quoted || is_comment || s->p[n] != ';'); n++) quoted ^= s->p[n] == '"';
    Str found = trim((Str){s->p, n});
    *s = from(*s, n < s->n ? n + 1 : n);
    if (!is_comment && (found.n || !s->n)) return found;
    if (!s->n) return (Str){0};
  }
}
// `subgraph id [Title]`, or `subgraph Title`
static int open_group(Diagram *d, Str s) {
  if (!s.n || d->group_count == MOST_GROUPS) return 0;
  Group *group = &d->groups[d->group_count];
  Str rest = s, id = read_id(&rest);
  rest = trim(rest);
  if (id.n && rest.n && *rest.p == '[') {
    if (rest.p[rest.n - 1] != ']') return 0;
    s = (Str){rest.p + 1, rest.n - 2};
  } else {
    id = s.n > 1 && *s.p == '"' ? trim((Str){s.p + 1, s.n - 2}) : s;
  }
  if (!read_text(&group->title, s) || find_group(d, id) >= 0) return 0;
  group->id = id, group->parent = d->open;
  d->open = d->group_count++;
  return 1;
}
static void close_group(Diagram *d) { // what is named in two groups is in the one that ends first
  for (int i = 0; i < d->node_count; i++) {
    if (d->nodes[i].group < 0 && d->nodes[i].named_in >> d->open & 1) d->nodes[i].group = d->open;
  }
  d->open = d->groups[d->open].parent;
}
// `one --> two`, of groups: these are no nodes. 0: what that means is not clear.
static int find_named_groups(Diagram *d) {
  int *now = scrap(d, d->node_count * sizeof(int)), *group = scrap(d, d->node_count * sizeof(int)), count = 0;
  for (int i = 0; i < d->node_count; i++) {
    Box *node = &d->nodes[i];
    group[i] = find_group(d, node->id);
    now[i] = group[i] < 0 ? count : -1;
    if (group[i] < 0) d->nodes[count++] = *node;
    else if (node->has_shape || node->named_in || node->look.fill.n) return 0;
  }
  d->node_count = count;
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    link->from_group = group[link->from], link->to_group = group[link->to];
    link->from = now[link->from], link->to = now[link->to];
    int a = link->from_group, b = link->to_group;
    if (a >= 0 && is_in(d, b >= 0 ? b : d->nodes[link->to].group, a)) return 0;
    if (b >= 0 && is_in(d, a >= 0 ? a : d->nodes[link->from].group, b)) return 0;
    d->names_groups |= a >= 0 || b >= 0;
  }
  for (int g = 0; g < d->group_count; g++) { // none is empty
    int i = 0;
    while (i < count && !is_in(d, d->nodes[i].group, g)) i++;
    if (i == count) return 0;
  }
  return 1;
}

static int read_diagram(Diagram *d, Str s) {
  if (find_text(s.p, s.n, "%%{", 3)) return 0; // settings
  Str first = next_statement(&s), word = read_id(&first);
  if (!same(word, S("graph")) && !same(word, S("flowchart"))) return 0;
  first = trim(first);
  if (!first.n || same(first, S("TD")) || same(first, S("TB"))) d->direction = 'D';
  else if (same(first, S("BT"))) d->direction = 'U';
  else if (same(first, S("LR"))) d->direction = 'R';
  else if (same(first, S("RL"))) d->direction = 'L';
  else return 0;
  // Classes come first here: they are often defined at the end
  Str rest = s;
  for (Str line; (line = next_statement(&rest)).n;) {
    if (!starts(line, S("classDef "))) continue;
    line = trim(from(line, 9));
    Str name = read_id(&line);
    Paint look = {{0}};
    if (!name.n || d->class_count == 40 || !read_look(line, &look)) return 0;
    d->classes[d->class_count++] = (Class){name, look};
  }
  d->open = -1;
  for (Str line; (line = next_statement(&s)).n;) {
    if (starts(line, S("subgraph")) && (line.n == 8 || blank(line.p[8]))) {
      if (!open_group(d, trim(from(line, 8)))) return 0;
    } else if (d->open >= 0 && same(line, S("end"))) {
      close_group(d);
    } else if (d->open >= 0 && starts(line, S("direction "))) {
      // All goes in the direction of the whole
    } else if (!read_statement(d, line)) {
      return 0;
    }
  }
  return d->node_count > 0 && d->open < 0 && (!d->group_count || find_named_groups(d));
}

// ---- Where all goes

static int root_of(int n) { // rounded up
  int root = 0;
  while ((int64_t)root * root < n) root++;
  return root;
}
static void measure(Diagram *d, Box *node) {
  int w = node->text_width, h = node->line_count * LINE, width = w + 24 * PX, height = h + 20 * PX;
  if (node->kind == LABEL) width = w + 8 * PX, height = h + 4 * PX;
  else if (node->shape == DIAMOND) height = 2 * h + 20 * PX, width = (int)((int64_t)w * height / (height - h)) + 24 * PX;
  else if (node->shape == CIRCLE) width = height = (root_of((w / PX) * (w / PX) + (h / PX) * (h / PX)) + 16) * PX;
  else if (node->shape == STADIUM) width = w + height;
  else if (node->shape == CYLINDER) height += 16 * PX;
  else if (node->shape == DOUBLE) width += 16 * PX;
  else if (node->shape == HEXAGON) width += height / 2;
  else if (node->shape >= LEAN_RIGHT) width += height;
  node->width = width = (width + PX - 1) & -2 * PX, node->height = height;
  int is_down = d->direction == 'D' || d->direction == 'U';
  node->across = is_down ? width : height, node->along = is_down ? height : width;
}

// Links that close a circle go the other way, for the layers
static void turn_circles(Diagram *d, int at, char *state) {
  state[at] = 1;
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    if (link->from != at || link->turned) continue;
    if (state[link->to] == 1) link->turned = 1;
    else if (!state[link->to]) turn_circles(d, link->to, state);
  }
  state[at] = 2;
}

static void find_layers(Diagram *d) {
  Box *nodes = d->nodes;
  char *state = scrap(d, d->node_count);
  for (int i = 0; i < d->node_count; i++) if (!state[i]) turn_circles(d, i, state);
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    if (link->turned) {
      int from = link->from;
      link->from = link->to, link->to = from;
    }
    if (link->steps > 8) link->steps = 8;
    if (link->text.n) link->steps *= 2;
  }
  for (int moved = 1; moved;) { // as early as can be
    moved = 0;
    for (int i = 0; i < d->link_count; i++) {
      Link *link = &d->links[i];
      int least = nodes[link->from].layer + link->steps;
      if (nodes[link->to].layer < least) nodes[link->to].layer = least, moved = 1;
    }
  }
  for (int round = 0, moved = 1; moved && round < 50; round++) { // and near what they are linked to
    moved = 0;
    for (int n = 0; n < d->node_count; n++) {
      int low = 0, high = 1 << 20, ins = 0, outs = 0;
      for (int i = 0; i < d->link_count; i++) {
        Link *link = &d->links[i];
        if (link->to == n && ++ins && nodes[link->from].layer + link->steps > low) low = nodes[link->from].layer + link->steps;
        if (link->from == n && ++outs && nodes[link->to].layer - link->steps < high) high = nodes[link->to].layer - link->steps;
      }
      int to = outs > ins ? high : ins ? low : nodes[n].layer;
      if (to != nodes[n].layer) nodes[n].layer = to, moved = 1;
    }
  }
  for (int i = 0; i < d->node_count; i++) if (nodes[i].layer >= d->layers) d->layers = nodes[i].layer + 1;
}

typedef struct {
  int **rows, *sizes; // the nodes of each layer, in order
  Piece *pieces;
  int piece_count;
  int *ups, *downs; // pieces of a node: from first[n] to first[n + 1]
  int *first_up, *first_down;
} Rows;

static int64_t crossings(Diagram *d, Rows *r) {
  int64_t count = 0;
  for (int l = 0; l + 1 < d->layers; l++) {
    for (int i = 0; i < r->sizes[l]; i++) {
      for (int k = i + 1; k < r->sizes[l]; k++) {
        int a = r->rows[l][i], b = r->rows[l][k];
        for (int x = r->first_down[a]; x < r->first_down[a + 1]; x++) {
          for (int y = r->first_down[b]; y < r->first_down[b + 1]; y++) {
            count += d->nodes[r->pieces[r->downs[x]].b].order > d->nodes[r->pieces[r->downs[y]].b].order;
          }
        }
      }
    }
  }
  return count;
}
// How many more cross when a is before b than the other way round
static int better_swapped(Diagram *d, Rows *r, int a, int b) {
  int more = 0;
  for (int up = 0; up < 2; up++) {
    int *first = up ? r->first_up : r->first_down, *list = up ? r->ups : r->downs;
    for (int x = first[a]; x < first[a + 1]; x++) {
      for (int y = first[b]; y < first[b + 1]; y++) {
        Piece *p = &r->pieces[list[x]], *q = &r->pieces[list[y]];
        int i = d->nodes[up ? p->a : p->b].order, k = d->nodes[up ? q->a : q->b].order;
        more += (i > k) - (i < k);
      }
    }
  }
  return more > 0;
}

static void visit(Diagram *d, Rows *r, int n, char *seen) {
  if (seen[n]) return;
  seen[n] = 1;
  Box *node = &d->nodes[n];
  node->order = r->sizes[node->layer]++;
  r->rows[node->layer][node->order] = n;
  for (int i = r->first_down[n]; i < r->first_down[n + 1]; i++) visit(d, r, r->pieces[r->downs[i]].b, seen);
}

static void find_order(Diagram *d, Rows *r) {
  int count = d->node_count, *best = scrap(d, count * sizeof(int));
  int64_t *key = scrap(d, count * sizeof(int64_t)), least = INT64_MAX;
  for (int round = 0; round < 24 && least; round++) {
    for (int i = 1; round && i < d->layers; i++) { // by the middle of what each is linked to
      int is_down = round & 1, l = is_down ? i : d->layers - 1 - i;
      int *first = is_down ? r->first_up : r->first_down, *list = is_down ? r->ups : r->downs, *row = r->rows[l];
      for (int k = 0; k < r->sizes[l]; k++) {
        int n = row[k], links = first[n + 1] - first[n];
        int64_t sum = 0;
        for (int j = first[n]; j < first[n + 1]; j++) sum += d->nodes[is_down ? r->pieces[list[j]].a : r->pieces[list[j]].b].order;
        key[n] = links ? sum * 1024 / links : -1;
      }
      for (int k = 1; k < r->sizes[l]; k++) {
        int n = row[k], j = k;
        for (; j && key[n] >= 0 && key[row[j - 1]] > key[n]; j--) row[j] = row[j - 1];
        row[j] = n;
      }
      for (int k = 0; k < r->sizes[l]; k++) d->nodes[row[k]].order = k;
    }
    for (int again = 0, moved = 1; moved && again < 4; again++) {
      moved = 0;
      for (int l = 0; l < d->layers; l++) {
        int *row = r->rows[l];
        for (int k = 1; k < r->sizes[l]; k++) {
          int a = row[k - 1], b = row[k];
          if (!better_swapped(d, r, a, b)) continue;
          row[k - 1] = b, row[k] = a, moved = 1;
          d->nodes[a].order = k, d->nodes[b].order = k - 1;
        }
      }
    }
    int64_t crossed = crossings(d, r);
    if (crossed < least) {
      least = crossed;
      for (int n = 0; n < count; n++) best[n] = d->nodes[n].order;
    }
  }
  for (int n = 0; n < count; n++) d->nodes[n].order = best[n], r->rows[d->nodes[n].layer][best[n]] = n;
}

// Where links leave and reach a node: next to each other, in the order of the other ends
static void spread_links(Diagram *d, Rows *r) {
  for (int n = 0; n < d->node_count; n++) {
    Box *node = &d->nodes[n];
    if (node->kind != NODE) continue;
    for (int up = 0; up < 2; up++) {
      int *first = up ? r->first_up : r->first_down, *list = (up ? r->ups : r->downs) + first[n], count = first[n + 1] - first[n];
#define OTHER(i) d->nodes[up ? r->pieces[list[i]].a : r->pieces[list[i]].b].order
      for (int i = 1; i < count; i++) {
        for (int k = i; k && OTHER(k - 1) > OTHER(k); k--) {
          int swap = list[k];
          list[k] = list[k - 1], list[k - 1] = swap;
        }
      }
#undef OTHER
      int step = count ? node->across / 2 / count : 0;
      if (step > 18 * PX) step = 18 * PX;
      for (int i = 0; i < count; i++) {
        Link *link = &d->links[r->pieces[list[i]].link];
        int off = (2 * i - count + 1) * step / 2;
        if (up) link->off_to = off;
        else link->off_from = off;
      }
    }
  }
}

static int apart(Box *a, Box *b) { // the least, between their middles
  int gap = a->kind == NODE && b->kind == NODE ? 36 * PX : a->kind == BEND && b->kind == BEND ? 18 * PX : 22 * PX;
  return (a->across + b->across) / 2 + gap;
}

#include "groups.h"

// Each layer in turn: near the others, and as far from each other as they have to be.
// Those that would be too near move as one, to the middle of where they want to be.
static void find_places(Diagram *d, Rows *r) {
  typedef struct { int64_t sum, weight; int count; } Pool;
  Pool *pools = scrap(d, d->node_count * sizeof(Pool));
  for (int l = 0; l < d->layers; l++) {
    for (int k = 1; k < r->sizes[l]; k++) {
      Box *node = &d->nodes[r->rows[l][k]], *before = &d->nodes[r->rows[l][k - 1]];
      node->at = before->at + apart(before, node);
    }
  }
  for (int round = 0; round < 160; round++) {
    for (int i = 0; i < d->layers; i++) {
      int l = round & 1 ? d->layers - 1 - i : i, *row = r->rows[l], count = 0, offset = 0;
      for (int k = 0; k < r->sizes[l]; k++) {
        int n = row[k];
        Box *node = &d->nodes[n];
        if (k) offset += apart(&d->nodes[row[k - 1]], node);
        int64_t sum = 0, weight = 0;
        for (int up = 0; up < 2; up++) {
          if (round < 8 && up == (round & 1)) continue; // at first those that have their place
          int *first = up ? r->first_up : r->first_down, *list = up ? r->ups : r->downs;
          for (int j = first[n]; j < first[n + 1]; j++) {
            Piece *piece = &r->pieces[list[j]];
            Link *link = &d->links[piece->link];
            Box *other = &d->nodes[up ? piece->a : piece->b];
            int heavy = (node->kind != NODE) + (other->kind != NODE);
            int w = heavy == 2 ? 8 : heavy ? 2 : 3;
            int mine = node->kind != NODE ? 0 : up ? link->off_to : link->off_from;
            int its = other->kind != NODE ? 0 : up ? link->off_from : link->off_to;
            sum += (int64_t)w * (other->at + its - mine), weight += w;
          }
        }
        if (!weight) sum = node->at, weight = 1;
        pools[count++] = (Pool){sum - weight * offset, weight, 1};
        while (count > 1 && pools[count - 2].sum * pools[count - 1].weight > pools[count - 1].sum * pools[count - 2].weight) {
          count--;
          pools[count - 1].sum += pools[count].sum, pools[count - 1].weight += pools[count].weight, pools[count - 1].count += pools[count].count;
        }
      }
      offset = 0;
      for (int k = 0, pool = 0, left = 0; k < r->sizes[l]; k++) {
        if (k) offset += apart(&d->nodes[row[k - 1]], &d->nodes[row[k]]);
        if (!left) left = pools[pool++].count;
        left--;
        Pool *p = &pools[pool - 1];
        d->nodes[row[k]].at = (int)(p->sum / p->weight) + offset;
      }
    }
  }
}

// A link that is almost straight gets straight, where there is room
static void straighten(Diagram *d, Rows *r) {
  for (int l = 1; l < d->layers; l++) {
    for (int k = 0; k < r->sizes[l]; k++) {
      int n = r->rows[l][k];
      Box *node = &d->nodes[n];
      if (r->first_up[n + 1] - r->first_up[n] != 1) continue;
      Piece *piece = &r->pieces[r->ups[r->first_up[n]]];
      Box *other = &d->nodes[piece->a];
      if (node->kind == NODE && r->first_down[piece->a + 1] - r->first_down[piece->a] != 1) continue;
      int to = other->at + (other->kind == NODE ? d->links[piece->link].off_from : 0);
      if (abs(to - node->at) > 24 * PX) continue;
      if (k && to - d->nodes[r->rows[l][k - 1]].at < apart(&d->nodes[r->rows[l][k - 1]], node)) continue;
      if (k + 1 < r->sizes[l] && d->nodes[r->rows[l][k + 1]].at - to < apart(node, &d->nodes[r->rows[l][k + 1]])) continue;
      node->at = to;
    }
  }
}

// ---- Drawing

typedef struct { int from, size; } Band; // of a layer, along
typedef struct { Diagram *d; Buf *out; int width, height; } Pen;

static void put_number(Buf *out, int n) { // in pixels, with at most one decimal
  char text[24];
  int tenths = (n * 10 + (n < 0 ? -PX / 2 : PX / 2)) / PX;
  const char *sign = tenths < 0 ? "-" : "";
  if (tenths < 0) tenths = -tenths;
  int size = tenths % 10 ? snprintf(text, sizeof(text), "%s%d.%d", sign, tenths / 10, tenths % 10) : snprintf(text, sizeof(text), "%s%d", sign, tenths / 10);
  add(out, (Str){text, size});
}
static void to_screen(Pen *pen, int across, int along, int *x, int *y) {
  char to = pen->d->direction;
  *x = to == 'R' ? along : to == 'L' ? pen->width - along : across;
  *y = to == 'D' ? along : to == 'U' ? pen->height - along : across;
}
static void put_point(Pen *pen, char command, int across, int along) {
  int x, y;
  to_screen(pen, across, along, &x, &y);
  if (command) add_char(pen->out, command);
  else add_char(pen->out, ' ');
  put_number(pen->out, x), add_char(pen->out, ' '), put_number(pen->out, y);
}
static void put_numbers(Buf *out, const char *names[], const int *values, int count) {
  for (int i = 0; i < count; i++) {
    add_char(out, ' '), add(out, str(names[i])), add(out, S("=\"")), put_number(out, values[i]), add_char(out, '"');
  }
}
static void put_attribute(Buf *out, const char *name, Str value) {
  if (!value.n) return;
  add_char(out, ' '), add(out, str(name)), add(out, S("=\"")), add_escaped(out, value), add_char(out, '"');
}

// How far the edge of a node is from its middle, along, where a link comes in
static int edge_at(Diagram *d, Box *node, int off) {
  int half = node->along / 2, side = node->across / 2, is_down = d->direction == 'D' || d->direction == 'U';
  if (off < 0) off = -off;
  if (node->shape == DIAMOND) return (int)((int64_t)half * (side - off) / side);
  if (node->shape == CIRCLE) {
    int64_t square = (int64_t)half * half - (int64_t)off * off;
    int root = half;
    while ((int64_t)root * root > square) root--;
    return root;
  }
  if (is_down) return half;
  // From the side
  int lean = node->height / 4 * (node->shape == HEXAGON);
  if (lean) return half - (int)((int64_t)lean * off / side);
  if (node->shape == STADIUM && off > 0) {
    int64_t square = (int64_t)side * side - (int64_t)off * off;
    int root = side;
    while ((int64_t)root * root > square) root--;
    return half - side + root;
  }
  return node->shape >= LEAN_RIGHT ? half - node->height / 4 : half;
}

static void put_head(Pen *pen, char head, int across, int tip, int way) { // way: 1: along the layers
  Buf *out = pen->out;
  if (head == '>') {
    add(out, S("<path d=\"")), put_point(pen, 'M', across - 4 * PX, tip - way * HEAD), put_point(pen, 'L', across, tip);
    put_point(pen, 'L', across + 4 * PX, tip - way * HEAD), add(out, S("z\" fill=\"currentColor\" stroke=\"none\"/>"));
  } else if (head == 'o') {
    int x, y;
    to_screen(pen, across, tip - way * HEAD / 2, &x, &y);
    add(out, S("<circle")), put_numbers(out, (const char *[]){"cx", "cy", "r"}, (int[]){x, y, HEAD / 2}, 3), add(out, S("/>"));
  } else {
    add(out, S("<path d=\"")), put_point(pen, 'M', across - 4 * PX, tip - way * HEAD), put_point(pen, 'L', across + 4 * PX, tip);
    put_point(pen, 'M', across + 4 * PX, tip - way * HEAD), put_point(pen, 'L', across - 4 * PX, tip), add(out, S("\"/>"));
  }
}

// Where a group starts or ends, along
static int group_edge(Diagram *d, int group, Band *bands, int is_end) {
  Group *g = &d->groups[group];
  return is_end ? bands[g->last].from + bands[g->last].size + g->after : bands[g->first].from - g->before;
}

static void put_link_line(Pen *pen, Link *link, Band *bands) {
  Diagram *d = pen->d;
  Buf *out = pen->out;
  Box *first = &d->nodes[link->from], *last = &d->nodes[link->to];
  char head = link->turned ? link->tail : link->head, tail = link->turned ? link->head : link->tail;
  int at = first->at + link->off_from, along = first->start + first->along / 2 + edge_at(d, first, link->off_from);
  if (link->from_group >= 0) along = group_edge(d, link->from_group, bands, 1);
  int start = along, start_at = at, drawn;
  int tip = link->to_group >= 0 ? group_edge(d, link->to_group, bands, 0) : last->start + last->along / 2 - edge_at(d, last, link->off_to);
  add(out, S("<path d=\"")), put_point(pen, 'M', at, drawn = along + (tail ? HEAD : 0));
  for (int i = 0; i <= link->count; i++) {
    Box *next = i < link->count ? &d->nodes[d->chain[link->first + i]] : last;
    int to = next->at + (next == last ? link->off_to : 0);
    Band *band = &bands[next->layer], *before = &bands[next->layer - 1];
    int from = before->from + before->size + (i == 0 && tail ? HEAD : 0), end = band->from - (next == last && head ? HEAD : 0);
    if (from < drawn) from = drawn;
    if (next == last && link->to_group >= 0) end = tip - (head ? HEAD : 0);
    if (to != at) {
      if (from > drawn) put_point(pen, 'L', at, from);
      put_point(pen, 'C', at, (from + end) / 2), put_point(pen, 0, to, (from + end) / 2), put_point(pen, 0, to, end);
      at = to, drawn = end;
    }
    if (next->kind == LABEL) {
      if (next->start > drawn) put_point(pen, 'L', at, next->start);
      put_point(pen, 'M', at, drawn = next->start + next->along);
    }
  }
  put_point(pen, 'L', at, tip - (head ? HEAD : 0)), add_char(out, '"');
  if (link->line == '.') add(out, S(" stroke-dasharray=\"4 4\""));
  if (link->line == '=') add(out, S(" stroke-width=\"3\""));
  add(out, S("/>"));
  if (head) put_head(pen, head, at, tip, 1);
  if (tail) put_head(pen, tail, start_at, start, -1);
}

static void middle_of(Pen *pen, Box *node, int *x, int *y) { to_screen(pen, node->at, node->start + node->along / 2, x, y); }

static void put_polygon(Buf *out, const int *points, int count) {
  add(out, S("<path d=\""));
  for (int i = 0; i < count; i++) add_char(out, i ? 'L' : 'M'), put_number(out, points[2 * i]), add_char(out, ' '), put_number(out, points[2 * i + 1]);
  add(out, S("z\""));
}
static void put_looks(Buf *out, Paint *look) {
  put_attribute(out, "fill", look->fill);
  if (look->fill.n) add(out, S(" fill-opacity=\"1\""));
  put_attribute(out, "stroke", look->stroke);
  if (look->stroke.n) add(out, S(" stroke-opacity=\"1\""));
  put_attribute(out, "stroke-width", look->width), put_attribute(out, "stroke-dasharray", look->dash);
}
static void put_shape(Pen *pen, Box *node) {
  Buf *out = pen->out;
  int x, y, w = node->width, h = node->height;
  middle_of(pen, node, &x, &y);
  int l = x - w / 2, t = y - h / 2, r = l + w, b = t + h, lean = h / 2;
  if (node->shape == DIAMOND) put_polygon(out, (int[]){x, t, r, y, x, b, l, y}, 4);
  else if (node->shape == HEXAGON) put_polygon(out, (int[]){l + h / 4, t, r - h / 4, t, r, y, r - h / 4, b, l + h / 4, b, l, y}, 6);
  else if (node->shape == LEAN_RIGHT) put_polygon(out, (int[]){l + lean, t, r, t, r - lean, b, l, b}, 4);
  else if (node->shape == LEAN_LEFT) put_polygon(out, (int[]){l, t, r - lean, t, r, b, l + lean, b}, 4);
  else if (node->shape == WIDE_BELOW) put_polygon(out, (int[]){l + lean, t, r - lean, t, r, b, l, b}, 4);
  else if (node->shape == WIDE_ABOVE) put_polygon(out, (int[]){l, t, r, t, r - lean, b, l + lean, b}, 4);
  else if (node->shape == CIRCLE) add(out, S("<circle")), put_numbers(out, (const char *[]){"cx", "cy", "r"}, (int[]){x, y, w / 2}, 3);
  else if (node->shape == CYLINDER) {
    int e = 6 * PX;
#define P(command, a, b) add_char(out, command), put_number(out, a), add_char(out, ' '), put_number(out, b)
#define ARC(to, sweep) add_char(out, 'A'), put_number(out, w / 2), add_char(out, ' '), put_number(out, e), add(out, S(" 0 0 ")), add(out, sweep), P(' ', to, t + e)
    add(out, S("<path d=\"")), P('M', l, t + e), ARC(r, S("1")), P('L', r, b - e);
    add_char(out, 'A'), put_number(out, w / 2), add_char(out, ' '), put_number(out, e), add(out, S(" 0 0 1 ")), put_number(out, l), add_char(out, ' '), put_number(out, b - e);
    add(out, S("z")), P('M', l, t + e), ARC(r, S("0")), add(out, S("\""));
#undef ARC
#undef P
  } else {
    int corner = node->shape == STADIUM ? h / 2 : node->shape == ROUND ? 10 * PX : 3 * PX;
    add(out, S("<rect")), put_numbers(out, (const char *[]){"x", "y", "width", "height", "rx"}, (int[]){l, t, w, h, corner}, 5);
  }
  put_looks(out, &node->look), add(out, S("/>"));
  if (node->shape == DOUBLE) {
    add(out, S("<path d=\"M")), put_number(out, l + 8 * PX), add_char(out, ' '), put_number(out, t), add_char(out, 'V'), put_number(out, b);
    add_char(out, 'M'), put_number(out, r - 8 * PX), add_char(out, ' '), put_number(out, t), add_char(out, 'V'), put_number(out, b), add(out, S("\"/>"));
  }
}

static void group_corner(Pen *pen, Group *group, Band *bands, int *x, int *y, int *right, int *bottom) {
  int g = group - pen->d->groups, start = group_edge(pen->d, g, bands, 0), end = group_edge(pen->d, g, bands, 1);
  int x1, y1, x2, y2;
  to_screen(pen, group->left, start, &x1, &y1), to_screen(pen, group->right, end, &x2, &y2);
  *x = x1 < x2 ? x1 : x2, *y = y1 < y2 ? y1 : y2, *right = x1 < x2 ? x2 : x1, *bottom = y1 < y2 ? y2 : y1;
}
static void put_group(Pen *pen, Group *group, Band *bands) {
  int x, y, right, bottom;
  group_corner(pen, group, bands, &x, &y, &right, &bottom);
  add(pen->out, S("<rect")), put_numbers(pen->out, (const char *[]){"x", "y", "width", "height", "rx"}, (int[]){x, y, right - x, bottom - y, 6 * PX}, 5);
  put_looks(pen->out, &group->title.look), add(pen->out, S("/>"));
}

// Black or white, for a fill like #e1f5fe. Other fills: black, which most of them need.
static Str color_on(Str fill) {
  int value[6], n = 0;
  if (!fill.n || *fill.p != '#' || (fill.n != 4 && fill.n != 7)) return S("#111");
  for (size_t i = 1; i < fill.n; i++) {
    char c = fill.p[i];
    value[n++] = c >= '0' && c <= '9' ? c - '0' : ((c | 32) >= 'a' && (c | 32) <= 'f') ? (c | 32) - 'a' + 10 : 0;
  }
  int step = n == 3 ? 1 : 2, light = 0;
  static const int SHARE[] = {299, 587, 114};
  for (int i = 0; i < 3; i++) light += SHARE[i] * (step == 1 ? value[i] * 17 : value[2 * i] * 16 + value[2 * i + 1]);
  return light > 128000 ? S("#111") : S("#fff");
}
static void put_text(Pen *pen, Box *node) {
  Buf *out = pen->out;
  int x, y;
  middle_of(pen, node, &x, &y);
  y += 5 * PX - (node->line_count - 1) * LINE / 2 + (node->shape == CYLINDER ? 6 * PX : 0);
  for (int i = 0; i < node->line_count; i++, y += LINE) {
    if (!node->lines[i].n) continue;
    add(out, S("<text")), put_numbers(out, (const char *[]){"x", "y"}, (int[]){x, y}, 2);
    if (node->look.color.n) put_attribute(out, "fill", node->look.color);
    else if (node->look.fill.n) put_attribute(out, "fill", color_on(node->look.fill));
    add_char(out, '>'), add_escaped(out, node->lines[i]), add(out, S("</text>"));
  }
}
static void put_title(Pen *pen, Group *group, Band *bands) { // at the top left, where fewer links come in
  Buf *out = pen->out;
  int x, y, right, bottom;
  group_corner(pen, group, bands, &x, &y, &right, &bottom);
  y += 20 * PX;
  for (int i = 0; i < group->title.line_count; i++, y += LINE) {
    if (!group->title.lines[i].n) continue;
    add(out, S("<text")), put_numbers(out, (const char *[]){"x", "y"}, (int[]){x + PAD, y}, 2), add(out, S(" text-anchor=\"start\" font-weight=\"600\""));
    Paint *look = &group->title.look;
    if (look->color.n || look->fill.n) put_attribute(out, "fill", look->color.n ? look->color : color_on(look->fill));
    add_char(out, '>'), add_escaped(out, group->title.lines[i]), add(out, S("</text>"));
  }
}
static void put_words(Buf *out, Box *node) {
  for (int i = 0, first = 1; i < node->line_count; i++) {
    if (!node->lines[i].n) continue;
    if (!first) add_char(out, ' ');
    add_escaped(out, node->lines[i]), first = 0;
  }
}

static Box *end_of(Diagram *d, Link *link, int is_to) {
  int group = is_to ? link->to_group : link->from_group;
  return group >= 0 ? &d->groups[group].title : &d->nodes[is_to ? link->to : link->from];
}

static int lay_out(Diagram *d) { // adds the bends and the texts of links; 0: it is too large
  int real = d->node_count, count = real, pieces = 0;
  find_spans(d);
  for (int g = 0; g < d->group_count; g++) count += d->groups[g].last + 1 - d->groups[g].first;
  for (int i = 0; i < d->link_count; i++) count += d->nodes[d->links[i].to].layer - d->nodes[d->links[i].from].layer - 1;
  if (count > MOST_BENDS) return 0;
  Box *nodes = scrap(d, count * sizeof(Box));
  memcpy(nodes, d->nodes, real * sizeof(Box));
  d->nodes = nodes, d->chain = scrap(d, count * sizeof(int));
  for (int g = d->group_count; g--;) { // where a group has nothing
    for (int l = d->groups[g].first; l <= d->groups[g].last; l++) {
      int n = 0;
      while (n < d->node_count && (nodes[n].layer != l || !is_in(d, nodes[n].group, g))) n++;
      if (n == d->node_count) nodes[d->node_count++] = (Box){.kind = FILL, .layer = l, .group = g};
    }
  }
  Rows r = {.rows = scrap(d, d->layers * sizeof(int *)), .sizes = scrap(d, d->layers * sizeof(int)), .pieces = scrap(d, (count + d->link_count) * sizeof(Piece))};
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    int from = nodes[link->from].layer, to = nodes[link->to].layer, before = link->from;
    link->first = d->chain_count;
    for (int l = from + 1; l < to; l++) {
      int n = d->node_count++;
      nodes[n] = (Box){.kind = BEND, .layer = l, .group = d->group_count ? group_of_bend(d, link, l) : -1};
      if (link->text.n && l == (from + to) / 2) {
        nodes[n].kind = LABEL, link->label = n;
        if (!read_text(&nodes[n], link->text)) return 0;
        measure(d, &nodes[n]);
      }
      d->chain[d->chain_count++] = n, link->count++;
      r.pieces[pieces++] = (Piece){before, n, i};
      before = n;
    }
    r.pieces[pieces++] = (Piece){before, link->to, i};
  }
  r.piece_count = pieces;
  for (int up = 0; up < 2; up++) {
    int *first = scrap(d, (count + 2) * sizeof(int)), *list = scrap(d, (pieces + 1) * sizeof(int));
#define MINE(i) (up ? r.pieces[i].b : r.pieces[i].a)
    for (int i = 0; i < pieces; i++) first[MINE(i) + 2]++;
    for (int n = 2; n < count + 2; n++) first[n] += first[n - 1];
    for (int i = 0; i < pieces; i++) list[first[MINE(i) + 1]++] = i;
#undef MINE
    if (up) r.first_up = first, r.ups = list;
    else r.first_down = first, r.downs = list;
  }
  count = d->node_count;
  for (int n = 0; n < count; n++) r.sizes[nodes[n].layer]++;
  for (int l = 0; l < d->layers; l++) r.rows[l] = scrap(d, (r.sizes[l] + 1) * sizeof(int)), r.sizes[l] = 0;
  char *seen = scrap(d, count);
  for (int l = 0; l < d->layers; l++) for (int n = 0; n < count; n++) if (nodes[n].layer == l) visit(d, &r, n, seen);
  find_order(d, &r);
  if (d->group_count) {
    Rules rules;
    find_group_order(d, &r);
    spread_links(d, &r);
    if (!make_rules(d, &r, &rules)) return 0;
    find_group_places(d, &r, &rules);
    return 1;
  }
  spread_links(d, &r);
  find_places(d, &r);
  straighten(d, &r);
  return 1;
}

static int draw_diagram(Buf *out, Str code) {
  Diagram *d = calloc(1, sizeof(Diagram));
  if (!d) fail("out of memory");
  size_t before = out->n;
  int is_drawn = 0;
  d->nodes = scrap(d, MOST_NODES * sizeof(Box));
  Paint usual = {{0}};
  if (!read_diagram(d, code)) goto done;
  for (int i = 0; i < d->class_count; i++) if (same(d->classes[i].name, S("default"))) usual = d->classes[i].look;
  for (int i = 0; i < d->node_count; i++) {
    Paint look = usual;
    add_look(&look, &d->nodes[i].look), add_look(&look, &d->nodes[i].own);
    d->nodes[i].look = look;
    measure(d, &d->nodes[i]);
  }
  for (int i = 0; i < d->link_count; i++) {
    Box test = {0};
    d->links[i].text = trim(d->links[i].text);
    if (d->links[i].text.n && !read_text(&test, d->links[i].text)) goto done;
  }
  for (int g = 0; g < d->group_count; g++) add_look(&d->groups[g].title.look, &d->groups[g].title.own);
  if (!d->names_groups) find_layers(d);
  else if (!find_group_layers(d)) goto done;
  if (!lay_out(d)) goto done;

  // How thick each layer is, and how far from the next: more where links go far to a side
  Band *bands = scrap(d, d->layers * sizeof(Band));
  char *has_node = scrap(d, d->layers);
  int *slant = scrap(d, (d->layers + 1) * sizeof(int)), left = INT_MAX, right = INT_MIN, margin = 4 * PX;
  for (int n = 0; n < d->node_count; n++) {
    Box *node = &d->nodes[n];
    if (node->along > bands[node->layer].size) bands[node->layer].size = node->along;
    has_node[node->layer] |= node->kind == NODE;
    if (node->at - node->across / 2 < left) left = node->at - node->across / 2;
    if (node->at + node->across / 2 > right) right = node->at + node->across / 2;
  }
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    int at = d->nodes[link->from].at + link->off_from;
    for (int k = 0; k <= link->count; k++) {
      Box *next = &d->nodes[k < link->count ? d->chain[link->first + k] : link->to];
      int to = next->at + (k == link->count ? link->off_to : 0), far = abs(to - at);
      if (far > slant[next->layer]) slant[next->layer] = far;
      at = to;
    }
  }
  int is_down = is_upright(d), along, *starts = scrap(d, d->layers * sizeof(int)), *ends = scrap(d, d->layers * sizeof(int));
  find_edges(d, starts, ends);
  for (int g = 0; g < d->group_count; g++) {
    if (d->groups[g].left < left) left = d->groups[g].left;
    if (d->groups[g].right > right) right = d->groups[g].right;
  }
  for (int again = 0, tight = -1; tight; again++) { // and again, when a group is shorter than its title
  tight = 0;
  along = margin + starts[0];
  for (int l = 0; l < d->layers; l++) {
    if (l) {
      int gap = has_node[l] && has_node[l - 1] ? (is_down ? 40 : 28) * PX : (is_down ? 28 : 18) * PX, more = slant[l] / 4;
      if (more > 90 * PX) more = 90 * PX;
      along += (more > gap ? more : gap) + ends[l - 1] + starts[l];
    }
    bands[l].from = along, along += bands[l].size;
  }
  for (int g = 0; g < d->group_count && !is_down && again < 2 * MOST_GROUPS; g++) {
    Group *group = &d->groups[g];
    Band *last = &bands[group->last];
    int more = title_width(group) - (last->from + last->size + group->after - bands[group->first].from + group->before);
    if (more > 0) { last->size += more, tight = 1; break; }
  }
  }
  for (int n = 0; n < d->node_count; n++) {
    Box *node = &d->nodes[n];
    node->at += margin - left;
    node->start = bands[node->layer].from + (bands[node->layer].size - node->along) / 2;
  }
  for (int g = 0; g < d->group_count; g++) d->groups[g].left += margin - left, d->groups[g].right += margin - left;
  int across = right - left + 2 * margin;
  along += margin + ends[d->layers - 1];
#define WHOLE(n) (((n) + PX - 1) / PX * PX)
  Pen pen = {d, out, WHOLE(is_down ? across : along), WHOLE(is_down ? along : across)};
#undef WHOLE
  add(out, S("<div class=\"diagram\" style=\"overflow-x:auto\"><svg viewBox=\"0 0 ")), put_number(out, pen.width), add_char(out, ' '), put_number(out, pen.height), add_char(out, '"');
  put_numbers(out, (const char *[]){"width", "height"}, (int[]){pen.width, pen.height}, 2);
  // On a narrow screen it gets smaller, but not too small to read
  add(out, S(" style=\"max-width:100%;height:auto;min-width:")), put_number(out, pen.width / (10 * PX) * 6 * PX), add(out, S("px\" role=\"img\" aria-label=\""));
  int first = 1;
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    if (!first) add(out, S(", "));
    put_words(out, end_of(d, link, link->turned)), add(out, S(" → "));
    if (link->text.n) put_words(out, &d->nodes[link->label]), add(out, S(": "));
    put_words(out, end_of(d, link, !link->turned)), first = 0;
  }
  for (int n = 0; !d->link_count && n < d->node_count; n++) {
    if (d->nodes[n].kind != NODE) continue;
    if (n) add(out, S(", "));
    put_words(out, &d->nodes[n]);
  }
  for (int g = 0; g < d->group_count; g++) {
    add(out, S("; ")), put_words(out, &d->groups[g].title), add(out, S(": "));
    first = 1;
    for (int i = 0; i < d->node_count + d->group_count; i++) {
      int is_group = i >= d->node_count, k = i - d->node_count;
      if (is_group ? d->groups[k].parent != g : d->nodes[i].group != g || d->nodes[i].kind != NODE) continue;
      if (!first) add(out, S(", "));
      put_words(out, is_group ? &d->groups[k].title : &d->nodes[i]), first = 0;
    }
  }
  add(out, S("\" font-size=\"14\" text-anchor=\"middle\" fill=\"currentColor\" stroke=\"none\">"));
  if (d->group_count) {
    add(out, S("<g class=\"subgraphs\" fill-opacity=\".04\" stroke=\"currentColor\" stroke-opacity=\".3\">"));
    for (int g = 0; g < d->group_count; g++) put_group(&pen, &d->groups[g], bands);
    add(out, S("</g>"));
  }
  if (d->link_count) {
    add(out, S("<g fill=\"none\" stroke=\"currentColor\" stroke-width=\"1.5\" opacity=\".65\">"));
    for (int i = 0; i < d->link_count; i++) put_link_line(&pen, &d->links[i], bands);
    add(out, S("</g>"));
  }
  add(out, S("<g fill-opacity=\".06\" stroke=\"currentColor\" stroke-opacity=\".5\">"));
  for (int n = 0; n < d->node_count; n++) if (d->nodes[n].kind == NODE) put_shape(&pen, &d->nodes[n]);
  add(out, S("</g>"));
  for (int n = 0; n < d->node_count; n++) if (d->nodes[n].kind < BEND) put_text(&pen, &d->nodes[n]);
  for (int g = 0; g < d->group_count; g++) put_title(&pen, &d->groups[g], bands);
  add(out, S("</svg></div>"));
  is_drawn = 1;
done:
  if (!is_drawn) out->n = before;
  for (Scrap *s = d->scraps, *next; s; s = next) next = s->next, free(s);
  free(d);
  return is_drawn;
}
