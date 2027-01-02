// eta.h: for who comes from Eta. Nothing here runs it: a template that still has
// Eta in it is an error, and the error says what to write instead of each tag.
// Only what is sure: for the rest it leads to the README.
#pragma once
#include "base.h"

static int is_name(Str s) { // `title`, `post.date`
  for (size_t i = 0; i < s.n; i++) if (!letter(s.p[i]) && !(i && ((s.p[i] >= '0' && s.p[i] <= '9') || s.p[i] == '.')) && s.p[i] != '_') return 0;
  return s.n && s.p[s.n - 1] != '.';
}
static Str quoted(Str s) { // what is in the quotes, when it is one text
  s = trim(s);
  if (s.n < 2 || !strchr("'\"`", *s.p) || s.p[s.n - 1] != *s.p) return S("");
  Str in = {s.p + 1, s.n - 2};
  return memchr(in.p, *s.p, in.n) || memchr(in.p, '$', in.n) || memchr(in.p, '\n', in.n) ? S("") : in;
}
static int is_call(Str s, Str name, Str *in) { // `name(…)`: what is in it
  if (!starts(s, name) || !ends(s, S(")")) || s.n < name.n + 2 || s.p[name.n] != '(') return 0;
  *in = trim((Str){s.p + name.n + 1, s.n - name.n - 2});
  return 1;
}

static Str eta_value(Str s) { // in {{ }}; nothing: not sure
  Str in, one;
  if (is_call(s, S("t"), &in)) {
    const char *comma = memchr(in.p, ',', in.n);
    Str key = quoted(comma ? (Str){in.p, comma - in.p} : in);
    const char *plus = find_text(in.p, in.n, "' + ", 4); // t('names.' + l)
    if (!comma && plus && is_name(one = from(in, plus + 4 - in.p)) && (key = quoted((Str){in.p, plus + 1 - in.p})).n) return text("t %.*s[%.*s]", ARG(key), ARG(one));
    if (!key.n || memchr(key.p, ' ', key.n)) return S("");
    return comma ? text("t %.*s name='…'", ARG(key)) : text("t %.*s", ARG(key));
  }
  if (is_call(s, S("inline_asset"), &in) && (one = quoted(in)).n) return GLUE(S("inline "), one);
  if (is_call(s, S("getRouteUrl"), &in) && (one = quoted(in)).n) return GLUE(S("url "), one);
  if (is_call(s, S("getLocalizedUrl"), &in) && starts(in, S("currentPage,")) && is_name(one = trim(from(in, 12)))) return GLUE(S("here "), same(one, S("defaultLocale")) ? S("default") : one);
  if (is_call(s, S("absoluteUrl"), &in) && ends(in, S("siteUrl"))) {
    in.n -= 7, in = trim(in);
    if (ends(in, S(","))) in.n--, one = eta_value(trim(in));
    else one = S("");
    return one.n ? GLUE(S("full "), one) : one;
  }
  if (same(s, S("defaultLocale"))) return S("default");
  if (same(s, S("rtl ? 'rtl' : 'ltr'"))) return S("direction");
  const char *other = find_text(s.p, s.n, " || ", 4), *none = find_text(s.p, s.n, " ?? ", 4);
  if (!other) other = none;
  if (other) return quoted(from(s, other + 4 - s.p)).n || same(from(s, other + 4 - s.p), S("''")) ? eta_value(trim((Str){s.p, other - s.p})) : S("");
  if (ends(s, S(".toUpperCase()")) && is_name(one = (Str){s.p, s.n - 14})) return GLUE(S("upper "), one);
  if (!is_name(s)) return S("");
  static const char *const not_here[] = {"themeColor", "siteUrl", "description", "rtl", "currentPage", "routes", "locales", "icons", "data", "frontmatter", "navItems", "alternates"};
  for (size_t i = 0; i < sizeof(not_here) / sizeof(*not_here); i++) if (same(s, str(not_here[i]))) return S("");
  if (starts(s, S("frontmatter."))) return GLUE(S("page."), from(s, 12));
  const char *front = find_text(s.p, s.n, ".frontmatter.", 13);
  return front ? GLUE((Str){s.p, front - s.p}, from(s, front + 12 - s.p)) : s;
}

static Str from_eta(Str tag) { // without <% and %>
  int raw = starts(tag, S("~")), in_page = raw || starts(tag, S("="));
  Str s = trim(in_page ? from(tag, 1) : tag), in, one;
  if (ends(s, S(";"))) s = trim((Str){s.p, s.n - 1});
  if (!in_page) {
    if (same(s, S("}"))) return S("{{ end }}");
    if (same(s, S("} else {"))) return S("{{ else }}");
    if (is_call(s, S("layout"), &in) && starts(one = quoted(in), S("/layouts/"))) return text("{{ layout %.*s }}", ARG(from(one, 9)));
    if (!ends(s, S("{"))) return S("");
    s = trim((Str){s.p, s.n - 1});
    if (starts(s, S("if ")) || starts(s, S("if("))) {
      s = trim(from(s, 2));
      if (!starts(s, S("(")) || !ends(s, S(")"))) return S("");
      s = trim((Str){s.p + 1, s.n - 2});
      static const char *const same_or_not[] = {" === ", " !== "};
      for (int i = 0; i < 2; i++) {
        const char *at = find_text(s.p, s.n, same_or_not[i], 5);
        if (!at) continue;
        Str a = eta_value(trim((Str){s.p, at - s.p})), b = trim(from(s, at + 5 - s.p));
        b = quoted(b).n ? b : is_name(b) ? eta_value(b) : S("");
        return a.n && b.n ? text("{{ if %.*s %s %.*s }}", ARG(a), i ? "!=" : "==", ARG(b)) : S("");
      }
      int not = starts(s, S("!"));
      if (is_call(from(s, not), S("isCurrentLocale"), &in) && is_name(in)) return text("{{ if %.*s %s locale }}", ARG(in), not ? "!=" : "==");
      one = is_name(s) ? eta_value(s) : S("");
      return one.n ? text("{{ if %.*s }}", ARG(one)) : one;
    }
    if (is_call(s, S("for "), &in) || is_call(s, S("for"), &in)) {
      const char *of = find_text(in.p, in.n, " of ", 4);
      Str each = of && starts(in, S("const ")) ? trim((Str){in.p + 6, of - in.p - 6}) : S(""), list = of ? trim(from(in, of + 4 - in.p)) : S("");
      if (!is_name(each)) return S("");
      if (same(list, S("alternates")) || same(list, S("locales"))) return text("{{ each %.*s in languages }}", ARG(each));
      if (same(list, S("navItems"))) return text("{{ each %.*s in menu }}", ARG(each));
      if (is_call(list, S("pagesIn"), &in) && (one = quoted(in)).n) return text("{{ each %.*s in pages %.*s }}", ARG(each), ARG(one));
    }
    return S("");
  }
  if (raw && is_call(s, S("include"), &in) && starts(one = quoted(in), S("/partials/"))) return text("{{ include %.*s }}", ARG(from(one, 10)));
  if (raw && is_call(s, S("body.replace"), &in)) { // '<!-- posts -->', () => include('/partials/posts')
    const char *arrow = find_text(in.p, in.n, ", () => ", 8);
    Str mark = arrow ? quoted((Str){in.p, arrow - in.p}) : S(""), name;
    if (mark.n && !memchr(mark.p, '\'', mark.n) && is_call(from(in, arrow + 8 - in.p), S("include"), &name) && starts(one = quoted(name), S("/partials/"))) {
      return text("{{ body with %.*s at '%.*s' }}", ARG(from(one, 10)), ARG(mark));
    }
  }
  one = eta_value(s);
  return one.n ? text("{{ %s%.*s }}", raw ? "raw " : "", ARG(one)) : one;
}

#define MOST_TAGS 30
// `start`: where the file begins; `rest`: from its first tag
static void fail_for_eta(const char *file, const char *start, Str rest) {
  Buf b = {0};
  const char *counted = start;
  int line = 1, tags = 0, unsure = 0;
  for (const char *at; rest.n && (at = find_text(rest.p, rest.n, "<%", 2));) {
    rest = from(rest, at + 2 - rest.p);
    const char *close = find_text(rest.p, rest.n, "%>", 2);
    Str tag = {rest.p, close ? (size_t)(close - rest.p) : rest.n};
    rest = from(rest, tag.n + (close ? 2 : 0));
    for (; counted < at; counted++) line += *counted == '\n';
    Str now = from_eta(tag);
    unsure |= !now.n;
    if (tags++ >= MOST_TAGS) continue;
    int is_long = tag.n > 70 || memchr(tag.p, '\n', tag.n);
    if (is_long) tag.n = tag.n > 70 ? 70 : tag.n;
    const char *end = memchr(tag.p, '\n', tag.n);
    if (end) tag.n = end - tag.p;
    while (is_long && tag.n && (tag.p[tag.n] & 0xC0) == 0x80) tag.n--; // not half a character
    add(&b, text("\n  line %d: <%%%.*s%s  ->  %.*s", line, ARG(tag), is_long ? "…" : "%>", ARG(now.n ? now : S("?"))));
  }
  if (tags > MOST_TAGS) add(&b, text("\n  … and %d more", tags - MOST_TAGS));
  Str all = as_str(b);
  fail("%s is for Eta, which Plumelet does not run. Write this instead:%.*s%s\nMore about it: https://github.com/guilbep/plumelet#coming-from-eta", file, ARG(all),
       unsure ? "\n  ?: depends on what the code is for" : "");
}
