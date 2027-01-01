// unit.c: parts of the program on their own. `build/unit`, made by `build.sh check`.
#define main plumelet_main
#include "../src/plumelet.c"
#undef main

static int checks, wrong;
#define SAME(found, expected) same_text(__LINE__, found, str(expected))
#define OK(condition) ok(__LINE__, condition, #condition)
static void same_text(int line, Str found, Str expected) {
  checks++;
  if (same(found, expected)) return;
  wrong++;
  printf("unit.c:%d\n  found    %.*s\n  expected %.*s\n", line, ARG(found), ARG(expected));
}
static void ok(int line, int condition, const char *what) {
  checks++;
  if (!condition) wrong++, printf("unit.c:%d: not so: %s\n", line, what);
}

static Str html(const char *s) {
  char *out = alloc(strlen(s) * 2 + 64);
  return (Str){out, minify_html(str(s), out)};
}
static Str css(const char *s) { return minify_css(str(s)); }
static Str js(const char *s) { return minify_js(str(s)); }
static Str escaped(const char *s) {
  Buf b = {0};
  add_escaped(&b, str(s));
  return as_str(b);
}
static Str colours(const char *language, const char *code) {
  Buf b = {0};
  highlight_code(&b, str(code), language_named(str(language)));
  return as_str(b);
}
static Str notes(const char *s) {
  Buf b = {0};
  Str out = with_notes(str(s), &b);
  return GLUE(out);
}
static Str diagram(const char *s) { // "no", or its parts
  Buf b = {0};
  return draw_diagram(&b, str(s)) ? as_str(b) : S("no");
}
static int has(Str s, const char *part) { return s.n && memmem(s.p, s.n, part, strlen(part)) != NULL; }
static Json *json(const char *s) {
  JsonIn in = {.p = s, .end = s + strlen(s), .file = "test"};
  return json_value(&in, 0);
}
static Str number(int n) {
  Buf b = {0};
  put_number(&b, n);
  return as_str(b);
}
static Str markdown(Markdown *m, const char *s, int complete) { // (size_t)-1: not by the fast one
  size_t n = strlen(s);
  char *in = alloc(n + MD_SLACK), *out = alloc(MD_ROOM(n)), *small = alloc(MD_ROOM(n));
  memcpy(in, s, n);
  size_t size = complete ? md_complete(m, in, n, out) : md_fast(m, in, n, out);
  if (!complete) return size == (size_t)-1 ? S("whole page") : (Str){out, size};
  return (Str){small, minify_html((Str){out, size}, small)};
}

static void test_texts(void) {
  SAME(trim(S("  a b \n")), "a b");
  SAME(trim(S("  ")), "");
  Str lines = S("a\n\nb");
  SAME(next_line(&lines), "a");
  SAME(next_line(&lines), "");
  SAME(next_line(&lines), "b");
  OK(!lines.n);
  OK(compare(S("a"), S("ab")) < 0 && compare(S("b"), S("ab")) > 0 && !compare(S("a"), S("a")));
  OK(starts(S("abc"), S("ab")) && !starts(S("a"), S("ab")) && ends(S("abc"), S("bc")) && !ends(S("c"), S("bc")));
  SAME(escaped("<a href=\"x\">'&'"), "&lt;a href=&quot;x&quot;&gt;&#39;&amp;&#39;");
  SAME(GLUE(S("a"), S(""), S("b")), "ab");
  OK(hash(S("a")) != hash(S("b")) && hash(S("abc")) == hash(S("abc")));
  List list = {0};
  const char *some[] = {"b", "a/b", "é", "a", "", "a-b"};
  for (int i = 0; i < 6; i++) push(&list, str(some[i]));
  sort_texts(&list);
  for (int i = 1; i < 6; i++) OK(compare(list.items[i - 1], list.items[i]) < 0);
}

static void test_json(void) {
  Json *j = json("{\"a\": [1, {\"b\": \"x\\n\\u00e9\\ud83e\\udd8a\"}], \"t\": true, \"e\": {}}");
  SAME(get_path(j, S("a.1.b"))->text, "x\né🦊");
  SAME(get_path(j, S("a.0"))->text, "1");
  OK(is(get(j, S("t")), "true") && !is(get(j, S("a")), "true"));
  OK(!get_path(j, S("a.2")) && !get_path(j, S("a.1.c")) && !get(j, S("nothing")));
}

static void test_minify(void) {
  SAME(html("<p>\n  a   b\n</p>\n\n<p> c </p>"), "<p> a b </p> <p> c </p>");
  SAME(html("<pre>\n a  b </pre>"), "<pre>\n a  b </pre>");
  SAME(html("a <!-- b --> c"), "a c");
  SAME(html("a <!--[if IE]> b <![endif]--> c"), "a <!--[if IE]> b <![endif]--> c");
  SAME(html("<a title=\"x  y\"   href=z>b</a>"), "<a title=\"x  y\"   href=z>b</a>");
  SAME(html("<script> a  =  1 </script>"), "<script> a  =  1 </script>");
  SAME(html("<textarea>  a\n  b </TEXTAREA>  c   d"), "<textarea>  a\n  b </TEXTAREA> c d");
  SAME(html("a<!-->  b  <!-- c --!>  d"), "a b d");
  SAME(html("a\tb\n\nc"), "a b c");
  OK(has_space(S("a b")) && has_space(S("a\n")) && !has_space(S("ab")) && !has_space(S("")));
  SAME(css("a { background: url( x  y.png ) }"), "a{background:url( x  y.png )}");
  SAME(css("a { b: 'x  y' } /* not closed"), "a{b:'x  y'}");
  SAME(css("a { color: red; }\n\n/* x */ b > c { margin: 0 auto; }"), "a{color:red}b > c{margin:0 auto}");
  SAME(css("a { width: calc(1px + 2px); content: \"a  b\" }"), "a{width:calc(1px + 2px);content:\"a  b\"}");
  SAME(js("// x\nlet a = 1; /* y */\nlet b = `a  ${ a }  b`;\n"), "let a=1;\nlet b=`a  ${ a }  b`;");
  OK(has(js("const r = /a  \\/b/g;  let s = a / b;"), "/a  \\/b/g"));
  OK(has(js("return\na"), "return\na"));
  SAME(js("a = b[/[/ ]  x/];"), "a=b[/[/ ]  x/];");
  SAME(js("x = `a ${ b }`  +  'c  d';"), "x=`a ${ b }` + 'c  d';");
  SAME(js("x = `${`  ${ a }  `}`;  y"), "x = `${`  ${ a }  `}`;  y"); // left alone
  SAME(js("a++  / b;"), "a++  / b;");
  SAME(js("a = /x"), "a = /x");
  OK(place_at_end(S("<p>a")) == IN_TEXT && place_at_end(S("<p class=\"a")) == IN_QUOTES && place_at_end(S("<p ")) == IN_TAG);
  OK(place_at_end(S("<p class='a")) == IN_APOSTROPHES && place_at_end(S("<script>a")) != IN_TEXT && place_at_end(S("a <")) == UNKNOWN);
  int is_href;
  const char *at = next_link(S("<img src=\"a\"><a href=\"b\">"), &is_href);
  OK(at && *at == 'a' && !is_href);
}

static void test_notes(void) {
  SAME(notes("no notes here"), "no notes here");
  OK(has(notes("!!! warning \"<b>\"\n\n    text\n"), "<div class=\"admonition warning\">"));
  OK(has(notes("!!! warning \"<b>\"\n\n    text\n"), "&lt;b&gt;"));
  OK(has(notes("???+ note\n\n    text\n"), "<details class=\"admonition note\" open>"));
  SAME(notes("```\n!!! note\n```\n"), "```\n!!! note\n```\n");
  OK(has(notes("> [!TIP]\n> x\n"), "admonition tip"));
  OK(has(notes("!!! NOTE\n\n    a\n\n    ```\n    !!! tip\n    ```\n\n    b\n\nc\n"), "\n```\n!!! tip\n```\n"));
  OK(has(notes("!!! my-kind\n\n    a\n"), ">My-kind<"));
  SAME(notes("````\n```\n!!! note\n````\n"), "````\n```\n!!! note\n````\n");
  SAME(notes("```\n``` x\n!!! note\n```\n"), "```\n``` x\n!!! note\n```\n");
  SAME(notes("> [!OTHER]\n> x\n"), "> [!OTHER]\n> x\n");
}

static void test_colours(void) {
  SAME(colours("js", "const a = 1;"), "<span class=\"k\">const</span> a = <span class=\"n\">1</span>;");
  SAME(colours("py", "x # if"), "x <span class=\"c\"># if</span>");
  SAME(colours("json", "{&quot;a&quot;: &quot;b&quot;}"), "{<span class=\"k\">&quot;a&quot;</span>: <span class=\"s\">&quot;b&quot;</span>}");
  OK(!language_named(S("nothing")) && !language_named(S("")) && language_named(S("JS")));
}

static void test_diagrams(void) {
  SAME(number(0), "0");
  SAME(number(16), "1");
  SAME(number(-24), "-1.5");
  SAME(number(1), "0.1");
  Str one = diagram("graph TD\n A[One] -->|x| B{Two}\n");
  OK(has(one, "aria-label=\"One → x: Two\"") && has(one, ">One</text>") && has(one, ">x</text>") && !has(one, "NaN"));
  OK(has(diagram("graph LR;A-->B;B-->A"), "A → B, B → A"));
  OK(has(diagram("flowchart\na & b --> c & d"), "a → c, a → d, b → c, b → d"));
  OK(has(diagram("graph TD\nA -- some text --> B"), "A → some text: B"));
  OK(has(diagram("graph TD\nA[\"<br/>\"]"), "<svg"));
  OK(has(diagram("graph TD\na-b.c --> d_e"), "a-b.c → d_e"));
  OK(has(diagram("graph TD\na---b"), "aria-label=\"a → b\"") || has(diagram("graph TD\na---b"), "aria-label=\"a – b\""));
  OK(has(diagram("graph TD\nA[\"a; b\"] --> C; C --> D"), "a; b → C, C → D"));
  OK(has(diagram("graph TD\nA[\"x\"] --> B[a # b]"), "x → a # b"));
  OK(has(diagram("graph TD\nA\nstyle A fill:#000"), "fill=\"#fff\">A"));
  OK(has(diagram("graph TD\nA\nstyle A fill:#ffe"), "fill=\"#111\">A"));
  OK(has(diagram("graph TD\nA:::x\nclassDef x fill:red"), "fill=\"red\" fill-opacity=\"1\""));
  // What is not known is not drawn in part
  const char *const not[] = {"", "graph", "graph TD\n", "graph XX\nA", "pie\n\"a\": 1", "graph TD\nsubgraph x\nA\nend", "graph TD\nA --> A", "graph TD\nA --> end",
                             "graph TD\nA[a", "graph TD\nA -->", "graph TD\nA --> |x B", "graph TD\nA[fa:fa-x y]", "graph TD\nA[a <b>c</b>]",
                             "graph TD\nclick A \"x\"", "graph TD\nA\nstyle A fill:url(javascript:x)", "graph TD\nA\nstyle A fill:\"><script>", "graph TD\nstyle B fill:red",
                             "graph TD\nA:::nothing", "%%{init: {}}%%\ngraph TD\nA", "graph TD\nA ~~~ B", "graph TD\nA[`x`]", "graph TD\nA[a #quot; b]", "graph TD\nA[fas:fa-x]",
                             "%%{init: {}}%%\ngraph TD\nA", "graph TD\nA --> B -- x", "graph TD\nA[\"a]", "graph TD\nA * B", "graph TD\nA -->|a <i>b</i>| B"};
  for (size_t i = 0; i < sizeof(not) / sizeof(*not); i++) SAME(diagram(not[i]), "no");
  OK(text_width(S("iii")) < text_width(S("mmm")) && text_width(S("é")) > 0 && !text_width(S("")));
  SAME(color_on(S("#fff")), "#111");
  SAME(color_on(S("#00008b")), "#fff");
}

static void test_markdown(void) {
  Markdown *m = md_new();
  int best = md_level;
  const char *const texts[] = {
    "a\n", "# T\n\na *b* `c`\n", "- a\n- b\n\n  c\n\nd\n", "http://a.b.(\n", "https://a.b?c&amp;d\n", "  - a\n\n\n    b\n", "![a](b.png) [c](d.md)\n",
    "- [ ] a\n- [x] b\n", "a\n\n---\n\nb\n", "```\na\n\n```\n\nb\n", "<div>\n\na\n\n</div>\n", "- a\n\n  ```\n  b\n  ```\n\nc\n", "**a **b** c**\n", "\n",
  };
  for (int level = 0; level <= best; level++) {
    md_level = level;
    for (size_t i = 0; i < sizeof(texts) / sizeof(*texts); i++) {
      Str fast = markdown(m, texts[i], 0);
      if (!same(fast, S("whole page"))) same_text(__LINE__, fast, markdown(m, texts[i], 1));
    }
    // That much has to stay with the fast one
    for (int i = 0; i < 9; i++) OK(!same(markdown(m, texts[i], 0), S("whole page")));
  }
  md_level = best;
  SAME(markdown(m, "# A\n\n# A\n\n# a!\n", 0), "<h1 id=\"a\">A</h1> <h1 id=\"a-1\">A</h1> <h1 id=\"a-2\">a!</h1>");
  SAME(markdown(m, "# 🦊\n", 0), "<h1 id=\"section\">🦊</h1>");
}

int main(void) {
  md_start();
  test_texts(), test_json(), test_minify(), test_notes(), test_colours(), test_diagrams(), test_markdown();
  printf("%d checks, %d wrong\n", checks, wrong);
  return wrong > 0;
}
