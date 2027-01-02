// highlight.h: colours for code, with `"highlight": true` in site.json. What the
// converter wrote in <pre><code class="language-js"> gets <span class="k"> around
// keywords and keys, "s" strings, "c" comments, "n" numbers. It looks at words, not
// at grammar: what it is not sure about stays as it is. HTML, Vue and Svelte have
// several languages in them: each part is coloured as its own.
#pragma once
#include "base.h"
#include "diagram.h"

typedef struct {
  const char *names, *words; // with spaces around each
  const char *line, *open, *close; // comments
  const char *quotes;
  enum { PLAIN, SHELL, KEYS_BEFORE_COLON, JSON_KEYS, KEYS_BEFORE_EQUALS, TAGS, VUE, SVELTE, ANY_CASE } kind;
  int long_quotes; // strings go on after the line: 1: all, 3: those with three quotes
} Language;

#define C_WORDS " if else for while do switch case default break continue return struct enum union typedef static const extern void int char short long float double unsigned signed sizeof goto inline volatile NULL "
static const Language LANGUAGES[] = {
  {" bash sh shell zsh console ", " if then else elif fi for while until do done case esac in function export cd echo sudo source return local set alias mkdir rm cp mv ls cat exit ", "#", 0, 0, "\"'", SHELL, 1},
  {" js jsx ts tsx javascript typescript mjs ", " const let var function return if else for while do of in import from export default new await async null undefined true false typeof instanceof class extends this super switch case break continue throw try catch finally yield interface type enum implements readonly as ", "//", "/*", "*/", "\"'`", PLAIN, 0},
  {" python py ", " def class return if elif else for while in import from as with try except finally raise not and or is None True False lambda yield async await pass break continue global nonlocal assert del match case self ", "#", 0, 0, "\"'", PLAIN, 3},
  {" json jsonc json5 ", " true false null ", "//", 0, 0, "\"", JSON_KEYS, 0},
  {" yaml yml ", " true false null ", "#", 0, 0, "\"'", KEYS_BEFORE_COLON, 0},
  {" toml ini env dotenv properties conf ", " true false ", "#", 0, 0, "\"'", KEYS_BEFORE_EQUALS, 0},
  {" html xml svg ", " ", 0, "<!--", "-->", "\"'", TAGS, 1},
  {" vue ", " ", 0, "<!--", "-->", "\"'", VUE, 1},
  {" svelte astro ", " ", 0, "<!--", "-->", "\"'", SVELTE, 1},
  {" css scss less ", " important from to and not ", 0, "/*", "*/", "\"'", KEYS_BEFORE_COLON, 0},
  {" sql ", " select from where and or not null insert into values update set delete create table index view drop alter add primary key foreign references join left right inner outer on group by order having limit offset as distinct union all case when then else end is in like between exists default unique constraint begin commit rollback with returning ", "--", "/*", "*/", "'\"", ANY_CASE, 1},
  {" dockerfile docker ", " FROM RUN CMD LABEL EXPOSE ENV ADD COPY ENTRYPOINT VOLUME USER WORKDIR ARG ONBUILD STOPSIGNAL HEALTHCHECK SHELL AS ", "#", 0, 0, "\"'", PLAIN, 0},
  {" makefile make ", " ifeq ifneq ifdef ifndef else endif include define endef export ", "#", 0, 0, "\"'", SHELL, 0},
  {" nginx ", " server location listen root index try_files return rewrite proxy_pass include upstream if on off ", "#", 0, 0, "\"'", SHELL, 0},
  {" c h ", C_WORDS, "//", "/*", "*/", "\"'", PLAIN, 0},
  {" cpp c++ cc hpp ", C_WORDS "class public private protected virtual template typename namespace using new delete this nullptr true false bool auto constexpr override final try catch throw ", "//", "/*", "*/", "\"'", PLAIN, 0},
  {" java kotlin kt csharp cs swift php ", " class interface enum record public private protected internal static final abstract void int long double float boolean bool char byte string var val let fun func function return if else for foreach while do switch when case default break continue new this super self null nil true false import package namespace using use try catch finally throw throws extends implements override guard struct protocol echo ", "//", "/*", "*/", "\"'", PLAIN, 0},
  {" go golang ", " func return if else for range switch case default break continue go defer chan select struct interface map type var const package import nil true false string int bool byte error ", "//", "/*", "*/", "\"'`", PLAIN, 0},
  {" rust rs ", " fn let mut pub struct enum impl trait for in if else match while loop return use mod crate self Self as where async await move ref const static true false None Some Ok Err ", "//", "/*", "*/", "\"'", PLAIN, 0},
  {" ruby rb ", " def end class module if elsif else unless while until do return yield require include begin rescue ensure raise nil true false self and or not then case when ", "#", 0, 0, "\"'", PLAIN, 0},
  {" r ", " function if else for while in repeat return next break TRUE FALSE NULL NA library ", "#", 0, 0, "\"'", PLAIN, 1},
};

static int has_word(const char *words, Str word, int any_case) {
  char key[40];
  if (!word.n || word.n > sizeof(key) - 3) return 0;
  key[0] = ' ', memcpy(key + 1, word.p, word.n), key[word.n + 1] = ' ', key[word.n + 2] = 0;
  return (any_case ? strcasestr(words, key) : strstr(words, key)) != NULL;
}
static const Language *language_named(Str name) {
  for (size_t i = 0; i < sizeof(LANGUAGES) / sizeof(*LANGUAGES); i++) if (has_word(LANGUAGES[i].names, name, 1)) return &LANGUAGES[i];
  return NULL;
}

// The character there, for an entity the one it means; `size`: of it
static int char_at(Str s, size_t i, size_t *size) {
  *size = 1;
  if (i >= s.n) return -1;
  if (s.p[i] != '&') return (unsigned char)s.p[i];
  static const struct { Str name; char is; } ENTITIES[] = {{{"&quot;", 6}, '"'}, {{"&lt;", 4}, '<'}, {{"&gt;", 4}, '>'}, {{"&amp;", 5}, '&'}, {{"&#39;", 5}, '\''}};
  for (int k = 0; k < 5; k++) if (starts(from(s, i), ENTITIES[k].name)) { *size = ENTITIES[k].name.n; return ENTITIES[k].is; }
  return '&';
}
static size_t past(Str s, size_t i, const char *marker) { // where it ends; 0: it is not there
  if (!marker) return 0;
  for (size_t size; *marker; marker++, i += size) if (char_at(s, i, &size) != *marker) return 0;
  return i;
}
static int in_word(int c) { return c == '_' || c == '$' || c >= 0x80 || (c >= '0' && c <= '9') || (c > 0 && letter(c)); }

// Where the string ends that starts at i; 0: it does not
static size_t past_string(Str s, size_t i, int quote, const Language *is) {
  size_t size, first;
  char three[] = {quote, quote, quote, 0};
  char_at(s, i, &first);
  size_t at = is->long_quotes == 3 ? past(s, i, three) : 0;
  int is_long = at || is->long_quotes == 1 || quote == '`';
  const char *end = at ? three : three + 2;
  for (at = at ? at : i + first; at < s.n; at += size) {
    size_t after = past(s, at, end);
    if (after) return after;
    int c = char_at(s, at, &size);
    if (c == '\n' && !is_long) return 0;
    if (c == '\\' && !(is->kind == SHELL && quote == '\'')) at += size, char_at(s, at, &size);
  }
  return 0;
}

static void add_span(Buf *out, char kind, Str s) {
  char open[] = "<span class=\"k\">";
  open[13] = kind;
  add(out, (Str){open, sizeof(open) - 1}), add(out, s), add(out, S("</span>"));
}

static void highlight_code(Buf *out, Str s, const Language *is) {
  size_t done = 0, size;
  int before = '\n', line_starts = 1; // the character before; only spaces and `-` so far in this line
#define MARK_AS(kind, to) (add(out, (Str){s.p + done, i - done}), add_span(out, kind, (Str){s.p + i, (to) - i}), done = i = (to), line_starts = 0, before = ')')
  for (size_t i = 0; i < s.n;) {
    int c = char_at(s, i, &size);
    size_t to;
    if (c == '\n') { i++, before = c, line_starts = 1; continue; }
    if (is->open && (to = past(s, i, is->open))) {
      size_t at = to, end = 0;
      while (at < s.n && !(end = past(s, at, is->close))) char_at(s, at, &size), at += size;
      if (!end) end = s.n;
      MARK_AS('c', end);
      continue;
    }
    if (is->line && past(s, i, is->line) && (*is->line == '#' ? blank(before) : before != ':')) {
      const char *end = memchr(s.p + i, '\n', s.n - i);
      to = end ? (size_t)(end - s.p) : s.n;
      MARK_AS('c', to);
      continue;
    }
    if (c > 0 && c < 0x80 && strchr(is->quotes, c) && (c != '\'' || !in_word(before) || is->long_quotes == 3) && (to = past_string(s, i, c, is))) {
      size_t next = to;
      while (next < s.n && s.p[next] == ' ') next++;
      int is_key = (is->kind == JSON_KEYS || (is->kind == KEYS_BEFORE_COLON && line_starts)) && next < s.n && s.p[next] == ':';
      MARK_AS(is_key ? 'k' : 's', to);
      continue;
    }
    if (line_starts && (is->kind == KEYS_BEFORE_COLON || is->kind == KEYS_BEFORE_EQUALS) && in_word(c)) {
      to = i;
      while (to < s.n && (in_word((unsigned char)s.p[to]) || strchr("./-", s.p[to]))) to++;
      size_t next = to;
      while (is->kind == KEYS_BEFORE_EQUALS && next < s.n && s.p[next] == ' ') next++;
      if (is->kind == KEYS_BEFORE_COLON ? next < s.n && s.p[next] == ':' && (next + 1 == s.n || blank(s.p[next + 1])) : next < s.n && s.p[next] == '=') {
        MARK_AS('k', to);
        continue;
      }
    }
    if (in_word(c)) {
      to = i;
      while (to < s.n && in_word((unsigned char)s.p[to])) to++;
      int is_number = c >= '0' && c <= '9';
      while (is_number && to + 1 < s.n && s.p[to] == '.' && in_word((unsigned char)s.p[to + 1])) {
        to++;
        while (to < s.n && in_word((unsigned char)s.p[to])) to++;
      }
      int after = char_at(s, to, &size);
      int is_apart = before != '.' && before != '-' && (is->kind != SHELL || (before != '/' && before != '=' && before != '$' && !(after > 0 && strchr("/=.-", after))));
      if (is_number && is_apart && after != '-' && before != '#') MARK_AS('n', to);
      else if (!is_number && is_apart && has_word(is->words, (Str){s.p + i, to - i}, is->kind == ANY_CASE)) MARK_AS('k', to);
      else i = to, before = 'a', line_starts = 0;
      continue;
    }
    if (c == '\\' && i + 1 < s.n && s.p[i + 1] != '\n') char_at(s, i + 1, &size), size++; // `\"`
    if (!blank(c) && c != '-') line_starts = is->kind == KEYS_BEFORE_COLON && is->open && (c == '{' || c == ';'); // CSS in one line
    i += size, before = c;
  }
#undef MARK_AS
  add(out, from(s, done));
}

// `</script>`, from i on: where it starts, or the end
static size_t end_of_part(Str s, size_t i, Str name) {
  for (; i < s.n; i++) {
    size_t at = past(s, i, "</");
    if (at && s.n - at >= name.n && !strncasecmp(s.p + at, name.p, name.n) && !in_word(at + name.n < s.n ? (unsigned char)s.p[at + name.n] : -1)) return i;
  }
  return s.n;
}
// The `}` that closes the one before i, with others in it, and strings; 0: there is none
static size_t end_of_braces(Str s, size_t i, const Language *js) {
  size_t size;
  for (int depth = 1; i < s.n; i += size) {
    int c = char_at(s, i, &size);
    if (c == '{') depth++;
    if (c == '}' && !--depth) return i;
    if (c == '"' || c == '\'' || c == '`') {
      size_t to = past_string(s, i, c, js);
      if (to) size = to - i;
    }
  }
  return 0;
}

static void highlight_any(Buf *out, Str s, const Language *is) {
  if (is->kind != TAGS && is->kind != VUE && is->kind != SVELTE) { highlight_code(out, s, is); return; }
  const Language *js = language_named(S("js")), *css = language_named(S("css"));
  size_t done = 0, size, tag = 0, tag_size = 0; // the name of the tag we are in
  int in_tag = 0, closes = 0;
#define KEEP(to) (add(out, (Str){s.p + done, (to) - done}), done = (to))
#define MARK_AS(kind, to) (KEEP(i), add_span(out, kind, (Str){s.p + i, (to) - i}), done = i = (to))
#define PART(language, to) (KEEP(i), highlight_code(out, (Str){s.p + i, (to) - i}, language), done = i = (to))
  for (size_t i = 0; i < s.n;) {
    size_t to;
    int c = char_at(s, i, &size);
    if (is->kind == SVELTE && !i && (to = past(s, 0, "---\n"))) { // Astro has its script there
      const char *end = find_text(s.p + to, s.n - to, "\n---", 4);
      if (end) { i = to; PART(js, (size_t)(end - s.p)); i += 4; continue; }
    }
    if (!in_tag && (to = past(s, i, is->open))) {
      size_t end = 0;
      while (to < s.n && !(end = past(s, to, is->close))) char_at(s, to, &size), to += size;
      MARK_AS('c', end ? end : s.n);
      continue;
    }
    if (!in_tag && c == '<') {
      size_t name = i + size;
      closes = name < s.n && s.p[name] == '/', name += closes;
      for (to = name; to < s.n && (in_word((unsigned char)s.p[to]) || strchr("-:.", s.p[to]));) to++;
      int first = name < s.n ? (unsigned char)s.p[name] : 0;
      if (to == name || !(letter(first) || first >= 0x80)) { i += size; continue; }
      i = name, tag = name, tag_size = to - name, in_tag = 1;
      MARK_AS('k', to);
      continue;
    }
    // {{ x }} in Vue, and {x} in Svelte, also in a tag
    if (c == '{' && (is->kind == SVELTE || (is->kind == VUE && !in_tag && past(s, i, "{{")))) {
      size_t from = i + (is->kind == VUE ? 2 : 1), end = end_of_braces(s, from, js);
      if (end) {
        i = from;
        if (is->kind == SVELTE && i < end && strchr("#:/@", s.p[i])) { // {#if x}, {:else}
          for (to = ++i; to < end && in_word((unsigned char)s.p[to]);) to++;
          if (to > i) MARK_AS('k', to);
        }
        PART(js, end);
        i += is->kind == VUE && i + 1 < s.n && s.p[i + 1] == '}' ? 2 : 1;
        continue;
      }
    }
    if (in_tag && (c == '"' || c == '\'') && (to = past_string(s, i, c, is))) { MARK_AS('s', to); continue; }
    i += size;
    if (!in_tag || c != '>') continue;
    in_tag = 0;
    Str name = {s.p + tag, tag_size};
    int is_script = name.n == 6 && !strncasecmp(name.p, "script", 6), is_style = name.n == 5 && !strncasecmp(name.p, "style", 5);
    if (closes || s.p[i - size - 1] == '/' || (!is_script && !is_style)) continue;
    to = end_of_part(s, i, name);
    PART(is_script ? js : css, to);
  }
  KEEP(s.n);
#undef PART
#undef MARK_AS
#undef KEEP
}

static int highlights, draws; // what site.json asks for
static size_t not_drawn_in; // the last page with a diagram that stays code, as `making`

static int draw_code(Buf *out, Str code) { // code as the converter wrote it
  Buf plain = {0};
  size_t size;
  for (size_t i = 0; i < code.n; i += size) add_char(&plain, char_at(code, i, &size));
  int is_drawn = draw_diagram(out, as_str(plain));
  free(plain.p);
  return is_drawn;
}

// All code in some HTML. `shifts`: how much further on what comes after each is now
typedef struct { size_t at, more; } Shift;
static int change_code(Buf *html, Buf *out, Shift **shifts, size_t *shift_count, size_t *shift_room) {
  static const char START[] = "<pre><code class=\"language-", END[] = "</code></pre>";
  const char *p = html->p, *end = p + html->n, *kept = p;
  *shift_count = 0, out->n = 0;
  while ((p = find_text(p, end - p, START, sizeof(START) - 1))) {
    const char *start = p;
    p += sizeof(START) - 1;
    const char *quote = memchr(p, '"', end - p), *code = quote + 2;
    if (!quote || code > end) break;
    const Language *is = highlights && quote[1] == '>' ? language_named((Str){p, quote - p}) : NULL;
    int is_diagram = draws && quote[1] == '>' && same((Str){p, quote - p}, S("mermaid"));
    const char *stop = memchr(code, '<', end - code); // there is none in it: then somebody else wrote this HTML
    if (!stop) break;
    p = stop;
    if ((!is && !is_diagram) || (size_t)(end - stop) < sizeof(END) - 1 || memcmp(stop, END, sizeof(END) - 1)) continue;
    size_t before = out->n;
    if (is_diagram) {
      add(out, (Str){kept, start - kept});
      if (!draw_code(out, (Str){code, stop - code})) { out->n = before, not_drawn_in = making; continue; }
      kept = stop + sizeof(END) - 1;
    } else {
      add(out, (Str){kept, code - kept});
      highlight_any(out, (Str){code, stop - code}, is);
      kept = stop;
    }
    if (*shift_count == *shift_room) *shifts = realloc(*shifts, (*shift_room = *shift_room * 2 + 16) * sizeof(Shift));
    (*shifts)[(*shift_count)++] = (Shift){kept - html->p, out->n - (kept - html->p)};
  }
  if (!*shift_count) return 0;
  add(out, (Str){kept, end - kept});
  reserve(out, 1);
  Buf swap = *html;
  *html = *out, *out = swap;
  return 1;
}
