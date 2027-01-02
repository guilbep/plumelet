// fields.h: the frontmatter, the part of YAML that pages use. Included by plumelet.c.
//
// All values are texts with a name. What is inside another gets both names, with a
// point: `hero:` with `title: Hi` in it is `page.hero.title`. A list of texts is
// `a, b`; one of more than texts has numbers: `page.links.0.url`. A name with others
// in it has those as its value, for `{{ if page.hero }}`.
#pragma once

static Str field(Fields *fields, Str name) {
  for (size_t i = 0; i < fields->count; i++) if (same(fields->items[i].name, name)) return fields->items[i].value;
  return (Str){0};
}

static void add_field(Fields *fields, Str name, Str value) {
  if (fields->count == fields->room) {
    fields->items = realloc(fields->items, (fields->room = fields->room * 2 + 8) * sizeof(Field));
  }
  fields->items[fields->count++] = (Field){name, value};
}

typedef struct { const char *p, *end, *start; Str file; Fields *fields; int depth; } Yaml; // `start`: of the line p is in

static void fail_at(Yaml *in, const char *at, const char *what) {
  const char *stop = at < in->end ? memchr(at, '\n', in->end - at) : NULL;
  Str line = trim((Str){at, (stop ? stop : in->end) - at});
  fail("src/pages/%.*s: %s: \"%.*s\"", ARG(in->file), what, ARG(line));
}

// To the next text, over empty lines and comments. How far in it is, or -1 at the end.
static int next_text(Yaml *in) {
  const char *p = in->p;
  while (p < in->end) {
    if (*p == '\n') in->start = ++p;
    else if (*p == ' ') p++;
    else if (*p == '\t') { while (p < in->end && blank(*p) && *p != '\n') p++; if (p < in->end && *p != '\n' && *p != '#') fail_at(in, p, "tabs cannot be before this, only spaces"); }
    else if (*p == '#' && (p == in->start || blank(p[-1]))) { while (p < in->end && *p != '\n') p++; }
    else break;
  }
  in->p = p;
  return p < in->end ? (int)(p - in->start) : -1;
}
static void skip_blanks(Yaml *in) { while (in->p < in->end && blank(*in->p) && *in->p != '\n') in->p++; }
static Str rest_of_line(Yaml *in) {
  const char *stop = memchr(in->p, '\n', in->end - in->p);
  return (Str){in->p, (stop ? stop : in->end) - in->p};
}
static int is_item(Yaml *in) { return *in->p == '-' && (in->p + 1 == in->end || blank(in->p[1])); }

// A text in quotes, from the first of them; in->p is then after it
static Str read_quoted(Yaml *in) {
  const char *first = in->p, *p = first + 1;
  char quote = *first;
  Buf out = {0};
  const char *stop = p;
  while (stop < in->end && *stop != '\n' && *stop != quote && *stop != '\\') stop++;
  if (stop < in->end && *stop == quote && (quote == '"' || stop + 1 == in->end || stop[1] != quote)) return in->p = stop + 1, (Str){p, stop - p};
  for (; p < in->end && *p != '\n'; p++) {
    if (*p == quote) {
      if (quote == '\'' && p + 1 < in->end && p[1] == quote) { add_char(&out, *p++); continue; }
      in->p = p + 1;
      return out.n ? as_str(out) : S("");
    }
    if (*p == '\\' && quote == '"' && p + 1 < in->end) {
      static const char FROM[] = "\"\\/nt ", TO[] = "\"\\/\n\t ";
      const char *at = p[1] && p[1] != '\n' ? strchr(FROM, p[1]) : NULL;
      if (!at) fail_at(in, p, "this is not supported in a text");
      add_char(&out, TO[at - FROM]), p++;
      continue;
    }
    add_char(&out, *p);
  }
  fail_at(in, first, "this quote is not closed in its line");
  return S("");
}

static void after_value(Yaml *in) { // only a comment may follow
  Str rest = rest_of_line(in);
  size_t n = 0;
  while (n < rest.n && blank(rest.p[n])) n++;
  if (n < rest.n && (rest.p[n] != '#' || !n)) fail_at(in, rest.p, "this is not expected after a value");
  in->p += rest.n;
}

// The name at in->p, if there is one: then in->p is after its colon
static int read_name(Yaml *in, Str *name, const char *ends_in) {
  const char *before = in->p;
  if (*before == '"' || *before == '\'') {
    Str line = rest_of_line(in);
    const char *close = memchr(line.p + 1, *before, line.n - 1);
    while (close && close + 1 < line.p + line.n && blank(close[1]) && close[1] != '\n') close++; // `"a" :`
    if (!close || close + 1 >= line.p + line.n || close[1] != ':') return 0;
    *name = read_quoted(in);
    while (*in->p == ' ') in->p++;
    return *in->p == ':' ? in->p++, 1 : (in->p = before, 0);
  }
  Str line = rest_of_line(in);
  if (line.n && strchr("#&*!%@`|>,[]{}", *line.p)) return 0;
  for (size_t i = 0; i < line.n; i++) {
    if (line.p[i] == '#' && i && blank(line.p[i - 1])) return 0;
    if (strchr(ends_in, line.p[i])) return 0;
    if (line.p[i] != ':' || (i + 1 < line.n && !blank(line.p[i + 1]) && !strchr(ends_in, line.p[i + 1]))) continue;
    *name = trim((Str){line.p, i});
    if (!name->n) return 0;
    in->p += i + 1;
    return 1;
  }
  return 0;
}

static Str inner_name(Str outer, Str name) { return outer.n ? text("%.*s.%.*s", ARG(outer), ARG(name)) : name; }
static void one_more(Buf *list, Str name) {
  if (list->n) add(list, S(", "));
  add(list, name);
}

// `[a, b]` and `{ a: 1 }`, in one line
static void read_inline(Yaml *in, Str name) {
  char close = *in->p == '[' ? ']' : '}';
  const char *first = in->p++;
  Buf list = {0};
  if (++in->depth > 40) fail_at(in, first, "this is too deep");
  for (int i = 0;; i++) {
    skip_blanks(in);
    if (in->p == in->end || *in->p == '\n') fail_at(in, first, "this is not closed in its line");
    if (*in->p == close) break;
    Str inner = text("%d", i);
    int has_name = read_name(in, &inner, ",[]{}"), is_simple = close == ']' && !has_name;
    if (close == '}' && !has_name) fail_at(in, in->p, "this is not `name: value`");
    if (close == ']' && has_name) fail_at(in, first, "names in such a list go in braces");
    Str whole = inner_name(name, inner);
    skip_blanks(in);
    if (in->p < in->end && (*in->p == '[' || *in->p == '{')) {
      read_inline(in, whole);
      is_simple = 0;
    } else {
      Str value;
      if (in->p < in->end && (*in->p == '"' || *in->p == '\'')) {
        value = read_quoted(in);
      } else {
        const char *from = in->p;
        while (in->p < in->end && !strchr(",[]{}\n", *in->p)) in->p++;
        value = trim((Str){from, in->p - from});
        if (value.n && (strchr("|>&*!%@`#", *value.p) || (*value.p == ':' && (value.n == 1 || blank(value.p[1]))))) fail_at(in, from, "this value is not supported");
      }
      if (is_simple) one_more(&list, value);
      else add_field(in->fields, whole, value);
    }
    if (!is_simple) one_more(&list, inner);
    skip_blanks(in);
    if (in->p < in->end && *in->p == ',') in->p++;
    else if (in->p == in->end || *in->p != close) fail_at(in, first, "this is not closed in its line");
  }
  in->p++, in->depth--;
  add_field(in->fields, name, list.n ? as_str(list) : S(""));
}

// After `|`, lines as they are; after `>`, as one
static Str read_lines(Yaml *in, int outer) {
  const char *first = in->p;
  int folds = *in->p++ == '>', keeps_end = 1;
  if (in->p < in->end && *in->p == '-') keeps_end = 0, in->p++;
  if (in->p < in->end && !blank(*in->p)) fail_at(in, first, "this value is not supported");
  after_value(in);
  Buf out = {0};
  int inside = -1, empty = 0, was_far = 0;
  while (in->p < in->end) { // at the end of a line
    const char *line = in->p + 1, *stop = line < in->end ? memchr(line, '\n', in->end - line) : NULL, *p = line;
    if (line >= in->end) break;
    if (!stop) stop = in->end;
    while (p < stop && *p == ' ') p++;
    if (p == stop && (inside < 0 || p - line <= inside)) { empty++, in->p = stop; continue; }
    if (p - line <= outer || (inside >= 0 && p - line < inside)) {
      if (p < stop && *p == '\t') fail_at(in, p, "tabs cannot be before this, only spaces");
      break;
    }
    if (inside < 0) {
      inside = p - line;
      while (empty) add_char(&out, '\n'), empty--;
    } else {
      int is_far = line[inside] == ' ' || line[inside] == '\t', as_is = !folds || is_far || was_far;
      if (as_is || empty) for (empty += as_is; empty; empty--) add_char(&out, '\n');
      else add_char(&out, ' ');
      was_far = is_far;
    }
    if (!out.n || inside == p - line) was_far = line[inside] == ' ' || line[inside] == '\t';
    add(&out, (Str){line + inside, stop - line - inside});
    empty = 0, in->p = stop;
  }
  if (inside < 0) return S("");
  if (keeps_end) add_char(&out, '\n');
  return as_str(out);
}

static void read_names(Yaml *in, int inside, Str outer);
static void read_items(Yaml *in, int inside, Str name);

// What comes after `name:` or `-`, that is `outer` far in. Whether it is a plain text,
// which goes to `value`: for a list. Others are added with that name.
static int read_value(Yaml *in, int outer, Str name, Str *value, int is_in_list) {
  skip_blanks(in);
  *value = S("");
  if (in->p == in->end || *in->p == '\n' || (*in->p == '#' && in->p > in->start && blank(in->p[-1]))) {
    Yaml before = *in;
    int inside = next_text(in);
    if (inside > outer && !is_item(in)) {
      Yaml here = *in;
      Str inner;
      if (read_name(in, &inner, "")) return *in = here, read_names(in, inside, name), 0;
    } else if (inside >= outer + is_in_list && is_item(in)) {
      return read_items(in, inside, name), 0;
    } else {
      return *in = before, 1;
    }
  }
  char c = *in->p;
  if (c == '[' || c == '{') return read_inline(in, name), after_value(in), 0;
  if (c == '|' || c == '>') return *value = read_lines(in, outer), 1;
  if (c == '"' || c == '\'') return *value = read_quoted(in), after_value(in), 1;
  if (strchr("&*!%@`,]}", c) || (c == ':' && (in->p + 1 == in->end || blank(in->p[1])))) fail_at(in, in->p, "this value is not supported");
  Buf all = {0};
  for (;;) { // and the lines that go on with it
    Str line = rest_of_line(in), part = line;
    for (size_t i = 1; i < line.n; i++) if (line.p[i] == '#' && blank(line.p[i - 1])) { part.n = i; break; }
    in->p += line.n;
    part = trim(part);
    if (all.n) add_char(&all, ' '), add(&all, part);
    else *value = part;
    if (part.n < trim(line).n) break; // a comment ends it
    Yaml before = *in;
    int inside = next_text(in);
    Str inner;
    if (inside <= outer) { *in = before; break; }
    Yaml here = *in;
    if (read_name(in, &inner, "") || is_item(&here) || *here.p == ':') fail_at(in, here.p, "this is too far in");
    *in = here;
    if (memchr(before.p, '#', here.p - before.p)) { *in = before; break; }
    if (!all.n) add(&all, *value);
    for (const char *p = before.p + 1; p < here.p; p++) if (*p == '\n') fail_at(in, here.p, "an empty line cannot be in a value");
  }
  if (all.n) *value = as_str(all);
  return 1;
}

static void read_names(Yaml *in, int inside, Str outer) {
  Buf names = {0};
  size_t place = in->fields->count;
  if (++in->depth > 40) fail_at(in, in->p, "this is too deep");
  if (outer.n) add_field(in->fields, outer, S(""));
  for (int at = (int)(in->p - in->start); at >= 0; at = next_text(in)) {
    if (at < inside || (is_item(in) && outer.n && at == inside)) break;
    const char *line = in->p;
    Str name, value;
    if (at > inside) fail_at(in, line, "this is too far in");
    if (is_item(in) || !read_name(in, &name, "")) fail_at(in, line, "this is not `name: value`");
    Str whole = inner_name(outer, name);
    if (read_value(in, inside, whole, &value, 0)) add_field(in->fields, whole, value);
    if (outer.n) one_more(&names, name);
  }
  if (outer.n) in->fields->items[place].value = as_str(names);
  in->depth--;
}

static void read_items(Yaml *in, int inside, Str name) {
  Buf list = {0};
  if (++in->depth > 40) fail_at(in, in->p, "this is too deep");
  for (int at = inside, i = 0; at >= 0; at = next_text(in), i++) {
    if (at < inside || (at == inside && !is_item(in))) break;
    if (at > inside) fail_at(in, in->p, "this is too far in");
    Str number = text("%d", i), inner, value, whole = inner_name(name, number);
    in->p++;
    skip_blanks(in);
    Yaml here = *in;
    if (in->p < in->end && *in->p != '\n' && *in->p != '#' && *in->p != '[' && *in->p != '{') {
      if (is_item(in)) { read_items(in, (int)(in->p - in->start), whole), one_more(&list, number); continue; }
      if (read_name(in, &inner, "")) {
        *in = here;
        read_names(in, (int)(in->p - in->start), whole), one_more(&list, number);
        continue;
      }
    }
    *in = here;
    one_more(&list, read_value(in, inside, whole, &value, 1) ? value : number);
  }
  in->depth--;
  add_field(in->fields, name, as_str(list));
}

// Returns where the text begins
static size_t read_fields(Str source, Fields *fields, Str file) {
  fields->count = 0;
  if (!starts(source, S("---\n"))) return 0;
  const char *p = source.p + 3, *end = source.p + source.n;
  for (;;) { // a `---` alone; without one it is a line and a heading
    p = find_text(p, end - p, "\n---", 4);
    if (!p) return 0;
    const char *after = p + 4;
    while (after < end && blank(*after) && *after != '\n') after++;
    if (after == end || *after == '\n') {
      Yaml in = {.p = source.p + 4, .end = p < source.p + 4 ? source.p + 4 : p, .start = source.p + 4, .file = file, .fields = fields};
      int inside = next_text(&in);
      if (inside >= 0) read_names(&in, inside, S(""));
      if (next_text(&in) >= 0) fail_at(&in, in.p, "this is less far in than the first line");
      for (size_t i = 1; i < fields->count; i++) {
        for (size_t k = 0; k < i; k++) {
          if (same(fields->items[i].name, fields->items[k].name)) fail("src/pages/%.*s: \"%.*s\" is there twice", ARG(file), ARG(fields->items[i].name));
        }
      }
      return after - source.p + (after < end);
    }
    p++;
  }
}
