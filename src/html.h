// html.h: what the plugin does to finished text: minify HTML and CSS, as
// minify-html.js and minify-assets.js.
#pragma once
#include "base.h"

static int letter(char c) { return (unsigned)((c | 32) - 'a') < 26; }
static int html_space(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }

static const char *VERBATIM[] = {"script", "style", "pre", "textarea", "title", "iframe", "noscript",
                                 "noembed", "noframes", "xmp", "plaintext", NULL};

// Where the tag ends whose name ends at p
static const char *end_of_tag(const char *p, const char *end) {
  int after_equals = 0;
  for (; p < end; p++) {
    if (*p == '>') return p + 1;
    if (after_equals && (*p == '"' || *p == '\'')) {
      if (!(p = memchr(p + 1, *p, end - p - 1))) return end;
      after_equals = 0;
    } else if (*p == '=') {
      after_equals = 1;
    } else if (!html_space(*p)) {
      after_equals = 0;
    }
  }
  return end;
}

// `out` has room for as much as `html`. Returns the size.
static size_t minify_html(Str html, char *out) {
  const char *p = html.p, *end = p + html.n, *kept = p;
  char *o = out;
  int ends_with_space = 0;
#define SKIP(start, to) ((start) > kept ? memmove(o, kept, (start) - kept) : 0, o += (start) - kept, kept = (to))
  while (p < end) {
    const char *start = p++;
    char c = *start;
    if (html_space(c)) {
      while (p < end && html_space(*p)) p++;
      if (ends_with_space) {
        SKIP(start, p);
      } else if (c == ' ') {
        if (p > start + 1) SKIP(start + 1, p);
      } else {
        SKIP(start, p);
        *o++ = ' ';
      }
      ends_with_space = 1;
      continue;
    }
    int before = ends_with_space;
    ends_with_space = 0;
    if (c != '<') {
      while (p < end && ((unsigned char)*p > '<' || (*p > ' ' && *p != '<') || (unsigned char)*p >= 0x80)) p++;
      continue;
    }
    if (p == end) break;
    int closes = *p == '/';
    if (p + closes < end && letter(p[closes])) {
      const char *name = p + closes, *q = name + 1;
      while (q < end && *q != '>' && *q != '/' && !blank(*q)) q++;
      p = end_of_tag(q, end);
      if (closes) continue;
      size_t size = q - name;
      for (const char **v = VERBATIM; *v; v++) {
        if (strlen(*v) != size || strncasecmp(*v, name, size)) continue;
        // Up to its end tag, as it is
        for (;; p++) {
          p = memchr(p, '<', end - p);
          if (!p) { p = end; break; }
          if (p + size + 2 > end || p[1] != '/' || strncasecmp(p + 2, *v, size)) continue;
          if (p + size + 2 < end && !strchr("/>", p[size + 2]) && !blank(p[size + 2])) continue;
          break;
        }
        break;
      }
      continue;
    }
    if (end - start >= 4 && !memcmp(start, "<!--", 4)) {
      const char *q = start + 4;
      if (q < end && *q == '>') q++;
      else if (q + 1 < end && q[0] == '-' && q[1] == '>') q += 2;
      else {
        for (;; q++) {
          q = find_text(q, end - q, "--", 2);
          if (!q) { q = end; break; }
          if (q + 2 < end && q[2] == '>') { q += 3; break; }
          if (q + 3 < end && q[2] == '!' && q[3] == '>') { q += 4; break; }
        }
      }
      const char *s = start + 4;
      int keep = (s < end && *s == '!') || (end - s >= 3 && !strncasecmp(s, "[if", 3)) || q[-1] != '>';
      p = q;
      if (!keep) {
        ends_with_space = before;
        SKIP(start, p);
      }
      continue;
    }
    if (*p == '!' || *p == '?' || *p == '/') {
      p = memchr(p, '>', end - p);
      p = p ? p + 1 : end;
    }
  }
  SKIP(end, end);
#undef SKIP
  size_t n = o - out, lead = 0;
  while (n && blank(out[n - 1])) n--;
  while (lead < n && blank(out[lead])) lead++;
  if (lead) memmove(out, out + lead, n -= lead);
  return n;
}

enum { UNKNOWN = -1, IN_TEXT = 0, IN_TAG, AFTER_EQUALS, IN_QUOTES, IN_APOSTROPHES, IN_VERBATIM };
// Reads tags as minify_html() does. `known`: how far it is known to be text; to go on
// from there when there is more.
static int place_after(Str html, size_t *known) {
  const char *p = html.p + *known, *end = html.p + html.n;
  while (p < end) {
    *known = p - html.p;
    const char *start = p = memchr(p, '<', end - p);
    if (!p) return IN_TEXT;
    if (++p == end) return UNKNOWN;
    int closes = *p == '/';
    if (p + closes == end) return UNKNOWN;
    if (letter(p[closes])) {
      const char *name = p + closes, *q = name + 1;
      while (q < end && *q != '>' && *q != '/' && !blank(*q)) q++;
      if (q == end) return UNKNOWN;
      int after_equals = 0;
      for (p = q; p < end && *p != '>'; p++) {
        if (after_equals && (*p == '"' || *p == '\'')) {
          char quote = *p;
          if (!(p = memchr(p + 1, quote, end - p - 1))) return quote == '"' ? IN_QUOTES : IN_APOSTROPHES;
          after_equals = 0;
        } else if (*p == '=') {
          after_equals = 1;
        } else if (!html_space(*p)) {
          after_equals = 0;
        }
      }
      if (p == end) return after_equals ? AFTER_EQUALS : IN_TAG;
      p++;
      if (closes) continue;
      size_t size = q - name;
      for (int v = 0; VERBATIM[v]; v++) {
        if (strlen(VERBATIM[v]) != size || strncasecmp(VERBATIM[v], name, size)) continue;
        for (;; p++) {
          const char *close = find_text(p, end - p, "</", 2);
          if (!close) return p < end && end[-1] == '<' ? UNKNOWN : IN_VERBATIM + v;
          p = close;
          if (p + size + 3 > end) return UNKNOWN;
          if (!strncasecmp(p + 2, VERBATIM[v], size) && (strchr("/>", p[size + 2]) || blank(p[size + 2]))) break;
        }
        break;
      }
      continue;
    }
    if (end - start >= 4 && !memcmp(start, "<!--", 4)) { // only the usual ones
      const char *close = find_text(start + 4, end - start - 4, "--", 2);
      if (!close || close == start + 4 || start[4] == '-' || start[4] == '>' || close + 2 >= end || close[2] != '>') return UNKNOWN;
      p = close + 3;
    } else if (*p == '!' || *p == '?' || *p == '/') {
      if (!(p = memchr(p, '>', end - p))) return UNKNOWN;
      p++;
    }
  }
  return IN_TEXT;
}
static int place_at_end(Str html) { return place_after(html, &(size_t){0}); }

static int has_space(Str s) {
  for (size_t i = 0; i < s.n; i++) if ((unsigned char)s.p[i] <= ' ' && blank(s.p[i])) return 1;
  return 0;
}

// The next `href="` or `src="`: where the link starts, or NULL
static const char *next_link(Str s, int *is_href) {
  const char *href = s.n ? find_text(s.p, s.n, "href=\"", 6) : NULL;
  const char *src = s.n ? find_text(s.p, href ? (size_t)(href - s.p) : s.n, "src=\"", 5) : NULL;
  *is_href = !src;
  return src ? src + 5 : href ? href + 6 : NULL;
}

static Str minify_css(Str css) {
  Buf b = {0};
  int space = 0, verbatim = 0; // whether the last byte is part of a string
#define LAST (b.n && !verbatim ? b.p[b.n - 1] : 0)
  for (size_t i = 0; i < css.n;) {
    const char *p = css.p + i;
    size_t left = css.n - i, n = 0;
    if (left > 1 && p[0] == '/' && p[1] == '*') {
      const char *close = find_text(p + 2, left - 2, "*/", 2);
      i = close ? (size_t)(close + 2 - css.p) : css.n;
      continue;
    }
    if (*p == '"' || *p == '\'') {
      for (n = 1; n < left && p[n] != *p; n++) n += p[n] == '\\';
      n = n < left ? n + 1 : 0;
    } else if (left > 4 && !strncasecmp(p, "url(", 4)) {
      size_t q = 4;
      while (q < left && blank(p[q])) q++;
      const char *close = q < left && p[q] != '"' && p[q] != '\'' ? memchr(p + q + 1, ')', left - q - 1) : NULL;
      if (close) n = close + 1 - p;
    }
    if (n) {
      if (space && !(LAST && strchr("{};,:", LAST))) add_char(&b, ' ');
      add(&b, (Str){p, n});
      space = 0;
      verbatim = 1;
      i += n;
      continue;
    }
    i++;
    if (blank(*p)) { space = 1; continue; }
    if (*p == '}' || *p == '{') {
      if (*p == '}' && LAST == ';') b.n--;
    } else if (space && !(LAST && strchr("{};,:", LAST))) {
      add_char(&b, ' ');
    }
    space = verbatim = 0;
    add_char(&b, *p);
  }
#undef LAST
  return trim(as_str(b));
}

// MD5 of whole blocks
static void md5_c(uint32_t h[4], const unsigned char *m, size_t blocks) {
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], w;
#define STEP(f, a, b, c, d, k, s, n) memcpy(&w, m + 4 * (k), 4), a += w + n, f(a, b, c, d), a = (a << s | a >> (32 - s)) + b;
#define F(a, b, c, d) a += ((c ^ d) & b) ^ d
#define G(a, b, c, d) a += ~d & c, a += d & b // in two, the second waits for b
#define H(a, b, c, d) a += (c ^ d) ^ b
#define I(a, b, c, d) a += (b | ~d) ^ c
  for (; blocks; blocks--, m += 64) {
    uint32_t a0 = a, b0 = b, c0 = c, d0 = d;
    STEP(F, a, b, c, d, 0, 7, 0xd76aa478) STEP(F, d, a, b, c, 1, 12, 0xe8c7b756) STEP(F, c, d, a, b, 2, 17, 0x242070db) STEP(F, b, c, d, a, 3, 22, 0xc1bdceee)
    STEP(F, a, b, c, d, 4, 7, 0xf57c0faf) STEP(F, d, a, b, c, 5, 12, 0x4787c62a) STEP(F, c, d, a, b, 6, 17, 0xa8304613) STEP(F, b, c, d, a, 7, 22, 0xfd469501)
    STEP(F, a, b, c, d, 8, 7, 0x698098d8) STEP(F, d, a, b, c, 9, 12, 0x8b44f7af) STEP(F, c, d, a, b, 10, 17, 0xffff5bb1) STEP(F, b, c, d, a, 11, 22, 0x895cd7be)
    STEP(F, a, b, c, d, 12, 7, 0x6b901122) STEP(F, d, a, b, c, 13, 12, 0xfd987193) STEP(F, c, d, a, b, 14, 17, 0xa679438e) STEP(F, b, c, d, a, 15, 22, 0x49b40821)
    STEP(G, a, b, c, d, 1, 5, 0xf61e2562) STEP(G, d, a, b, c, 6, 9, 0xc040b340) STEP(G, c, d, a, b, 11, 14, 0x265e5a51) STEP(G, b, c, d, a, 0, 20, 0xe9b6c7aa)
    STEP(G, a, b, c, d, 5, 5, 0xd62f105d) STEP(G, d, a, b, c, 10, 9, 0x02441453) STEP(G, c, d, a, b, 15, 14, 0xd8a1e681) STEP(G, b, c, d, a, 4, 20, 0xe7d3fbc8)
    STEP(G, a, b, c, d, 9, 5, 0x21e1cde6) STEP(G, d, a, b, c, 14, 9, 0xc33707d6) STEP(G, c, d, a, b, 3, 14, 0xf4d50d87) STEP(G, b, c, d, a, 8, 20, 0x455a14ed)
    STEP(G, a, b, c, d, 13, 5, 0xa9e3e905) STEP(G, d, a, b, c, 2, 9, 0xfcefa3f8) STEP(G, c, d, a, b, 7, 14, 0x676f02d9) STEP(G, b, c, d, a, 12, 20, 0x8d2a4c8a)
    STEP(H, a, b, c, d, 5, 4, 0xfffa3942) STEP(H, d, a, b, c, 8, 11, 0x8771f681) STEP(H, c, d, a, b, 11, 16, 0x6d9d6122) STEP(H, b, c, d, a, 14, 23, 0xfde5380c)
    STEP(H, a, b, c, d, 1, 4, 0xa4beea44) STEP(H, d, a, b, c, 4, 11, 0x4bdecfa9) STEP(H, c, d, a, b, 7, 16, 0xf6bb4b60) STEP(H, b, c, d, a, 10, 23, 0xbebfbc70)
    STEP(H, a, b, c, d, 13, 4, 0x289b7ec6) STEP(H, d, a, b, c, 0, 11, 0xeaa127fa) STEP(H, c, d, a, b, 3, 16, 0xd4ef3085) STEP(H, b, c, d, a, 6, 23, 0x04881d05)
    STEP(H, a, b, c, d, 9, 4, 0xd9d4d039) STEP(H, d, a, b, c, 12, 11, 0xe6db99e5) STEP(H, c, d, a, b, 15, 16, 0x1fa27cf8) STEP(H, b, c, d, a, 2, 23, 0xc4ac5665)
    STEP(I, a, b, c, d, 0, 6, 0xf4292244) STEP(I, d, a, b, c, 7, 10, 0x432aff97) STEP(I, c, d, a, b, 14, 15, 0xab9423a7) STEP(I, b, c, d, a, 5, 21, 0xfc93a039)
    STEP(I, a, b, c, d, 12, 6, 0x655b59c3) STEP(I, d, a, b, c, 3, 10, 0x8f0ccc92) STEP(I, c, d, a, b, 10, 15, 0xffeff47d) STEP(I, b, c, d, a, 1, 21, 0x85845dd1)
    STEP(I, a, b, c, d, 8, 6, 0x6fa87e4f) STEP(I, d, a, b, c, 15, 10, 0xfe2ce6e0) STEP(I, c, d, a, b, 6, 15, 0xa3014314) STEP(I, b, c, d, a, 13, 21, 0x4e0811a1)
    STEP(I, a, b, c, d, 4, 6, 0xf7537e82) STEP(I, d, a, b, c, 11, 10, 0xbd3af235) STEP(I, c, d, a, b, 2, 15, 0x2ad7d2bb) STEP(I, b, c, d, a, 9, 21, 0xeb86d391)
    a += a0, b += b0, c += c0, d += d0;
  }
#undef STEP
#undef F
#undef G
#undef H
#undef I
  h[0] = a, h[1] = b, h[2] = c, h[3] = d;
}
#if defined(__x86_64__) && !defined(NO_ASSEMBLY)
void md5_avx512(uint32_t state[4], const unsigned char *data, size_t blocks);
#endif
static void md5_blocks(uint32_t h[4], const unsigned char *m, size_t blocks) {
#if defined(__x86_64__) && !defined(NO_ASSEMBLY)
  if (md_level >= AVX512) { md5_avx512(h, m, blocks); return; }
#endif
  md5_c(h, m, blocks);
}

// The first 8 digits of the MD5, which the plugin puts in file names
static Str short_hash(Str data) {
  uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
  size_t whole = data.n / 64, left = data.n % 64, last = left < 56 ? 64 : 128;
  unsigned char end[128] = {0};
  md5_blocks(h, (const unsigned char *)data.p, whole);
  if (left) memcpy(end, data.p + whole * 64, left);
  end[left] = 0x80;
  for (int i = 0; i < 8; i++) end[last - 8 + i] = (uint64_t)data.n * 8 >> 8 * i;
  md5_blocks(h, end, last / 64);
  return text("%02x%02x%02x%02x", h[0] & 255, h[0] >> 8 & 255, h[0] >> 16 & 255, h[0] >> 24);
}

// JavaScript without its comments and spare spaces; names stay as they are, and
// lines too, which can end a statement. A text with something that is not sure
// (is this `/` a division?) is left as it was.
static Str minify_js(Str js) {
  Buf b = {0};
  const char *p = js.p, *end = p + js.n;
  int space = 0, line = 0; // seen since the last byte written
  Str word = {0};          // the last one, and nothing after it
  if (starts(js, S("#!"))) return js;
  while (p < end) {
    const char *start = p;
    char c = *p;
    if (c == '\n' || c == '\r') { line = 1; p++; continue; }
    if (blank(c)) { space = 1; p++; continue; }
    if (c == '/' && p + 1 < end && p[1] == '/') {
      if (p + 2 < end && p[2] == '#') return js; // a source map
      while (p < end && *p != '\n' && *p != '\r') {
        if ((unsigned char)*p == 0xE2) return js; // may be a line separator
        p++;
      }
      continue;
    }
    if (c == '/' && p + 1 < end && p[1] == '*') {
      const char *close = find_text(p + 2, end - p - 2, "*/", 2);
      if (!close) return js;
      for (; p < close; p++) line |= *p == '\n' || *p == '\r' || (unsigned char)*p == 0xE2;
      space = 1;
      p = close + 2;
      continue;
    }
    char last = b.n ? b.p[b.n - 1] : 0;
    if (c == '"' || c == '\'') {
      for (p++; p < end && *p != c; p++) {
        if (*p == '\n') return js;
        p += *p == '\\';
      }
      if (p++ >= end) return js;
    } else if (c == '`') {
      int depth = 0;
      for (p++; p < end && (depth || *p != '`'); p++) {
        if (*p == '\\') p++;
        else if (!depth && *p == '$' && p + 1 < end && p[1] == '{') depth++, p++;
        else if (depth && strchr("{`'\"/", *p)) return js; // more code in it
        else if (depth && *p == '}') depth--;
      }
      if (p++ >= end) return js;
    } else if (c == '/') {
      int divides = letter(last) || (last >= '0' && last <= '9') || last == '_' || last == '$' || last == ']';
      static const char *BEFORE[] = {"return", "typeof", "case", "in", "of", "delete", "void", "throw", "new", "else", "do", "yield", "await", "instanceof"};
      for (size_t i = 0; word.n && i < sizeof(BEFORE) / sizeof(*BEFORE); i++) if (same(word, str(BEFORE[i]))) return js;
      if (!last || strchr(")}+-`\"'", last) || (unsigned char)last >= 0x80) return js;
      p++;
      if (!divides) {
        int in_class = 0;
        for (; p < end && (in_class || *p != '/'); p++) {
          if (*p == '\n') return js;
          if (*p == '\\') p++;
          else if (*p == '[') in_class = 1;
          else if (*p == ']') in_class = 0;
        }
        if (p++ >= end) return js;
        while (p < end && letter(*p)) p++;
      }
    } else if (letter(c) || c == '_' || c == '$' || (unsigned char)c >= 0x80 || (c >= '0' && c <= '9')) {
      while (p < end && (letter(*p) || *p == '_' || *p == '$' || (unsigned char)*p >= 0x80 || (*p >= '0' && *p <= '9'))) p++;
    } else {
      if (c == '<' && p + 3 < end && !memcmp(p, "<!--", 4)) return js;
      p++;
    }
    if (b.n && (line || space)) {
      // None is needed next to these; a line may still end a statement
      int apart = !strchr("{[(,;=?:&|!~<>", last) && !strchr("}]),;=?:&|!~<>{([", c);
      if (line) add_char(&b, '\n');
      else if (apart) add_char(&b, ' ');
    }
    line = space = 0;
    size_t at = b.n;
    add(&b, (Str){start, p - start});
    word = letter(c) ? (Str){js.p + (start - js.p), b.n - at} : (Str){0};
  }
  return as_str(b);
}
