// markdown.c: Markdown to HTML, the same as the plugin makes.
//
// Two converters. The fast one knows the plain use of the usual syntax, and
// gives up on a block that it is not sure of. md4c then does that one, or the page
// when it is not clear where it ends: it knows all of CommonMark, and takes about
// ten times longer. fuzz.c compares them.
#define _GNU_SOURCE
#include "markdown.h"
#include "cpu.h"
#include "html.h"
#include "letters.h"
#include "../vendor/md4c/md4c-html.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef MD_WHY
#define NO (fprintf(stderr, "%s:%d\n", __FILE__, __LINE__), (size_t)-1)
#else
#define NO ((size_t)-1)
#endif

#ifdef MD_WHY
#define UNSURE (fprintf(stderr, "%s:%d %.40s\n", __FILE__, __LINE__, p), NULL)
#else
#define UNSURE NULL
#endif

typedef struct { char *text; size_t size; int last; } Id;
struct Markdown {
  uint64_t *bits; size_t bits_room;
  Id *ids; size_t ids_count, ids_room; // open addressing; a power of two
  uint32_t *taken; size_t taken_room;  // the places in it that are
  char *names; size_t names_size, names_room;
  char *raw; size_t raw_size, raw_room;
  char *out;
  MdLink *links; size_t links_count, links_room;
  const char *text, *end;
  char *part; size_t part_room; // of md4c, in a page of the fast one
  int parts;
  int defines; // whether there are `[name]: address`: 0: not looked yet, 1: no, 2: yes
};

const MdLink *md_links(const Markdown *m, size_t *count) {
  *count = m->links_count;
  return m->links;
}

// ---- What there is in assembly, and this processor can run

int md_level = NOTHING;
#if defined(__x86_64__) && !defined(NO_ASSEMBLY)
void md_index_avx2(const char *, size_t, uint64_t *);
void md_index_avx512(const char *, size_t, uint64_t *);
size_t md_slug_avx512(const char *, size_t, char *);
const char *find_avx2(const char *, size_t, const char *, size_t);
const char *find_avx512(const char *, size_t, const char *, size_t);

static int best_level(void) {
  if (!CPU_HAS("avx2", AVX2)) return NOTHING;
  if (!CPU_HAS("avx512bw", AVX512BW) || !CPU_HAS("avx512vl", AVX512VL)) return AVX2;
  return CPU_HAS("avx512vbmi2", AVX512_VBMI2) && CPU_HAS("bmi2", BMI2) ? AVX512_2 : AVX512;
}
#elif defined(__aarch64__) && !defined(NO_ASSEMBLY)
void md_index_neon(const char *, size_t, uint64_t *);
static int best_level(void) { return NEON; }
#else
static int best_level(void) { return NOTHING; }
#endif

void md_start(void) {
  md_level = getenv("NO_ASSEMBLY") ? NOTHING : best_level();
}

const char *find_text(const char *p, size_t n, const char *what, size_t k) {
  if (n < k) return NULL;
  if (k < 2) return k ? memchr(p, *what, n) : p;
#if defined(__x86_64__) && !defined(NO_ASSEMBLY)
  if (md_level == AVX512_2) return find_avx512(p, n, what, k);
  if (md_level >= AVX2 && n >= k + 31) return find_avx2(p, n, what, k);
#endif
  size_t i = 0;
#ifndef __TINYC__
  // The same in C: the first and the last character, at 16 places
  typedef uint8_t Bytes __attribute__((vector_size(16)));
  typedef uint64_t Halves __attribute__((vector_size(16)));
  Bytes first = (Bytes){0} + (uint8_t)what[0], last = (Bytes){0} + (uint8_t)what[k - 1];
  for (; i + k + 15 <= n; i += 16) {
    Bytes a, b;
    memcpy(&a, p + i, 16), memcpy(&b, p + i + k - 1, 16);
    Halves found = (Halves)((a == first) & (b == last));
    if (found[0] | found[1]) for (size_t j = i; j < i + 16; j++) if (p[j] == *what && !memcmp(p + j, what, k)) return p + j;
  }
#endif
  for (; i + k <= n; i++) if (p[i] == *what && !memcmp(p + i, what, k)) return p + i;
  return NULL;
}

Markdown *md_new(void) {
  return calloc(1, sizeof(Markdown));
}

static void *grow(void *p, size_t *room, size_t need, size_t unit) {
  if (need <= *room) return p;
  *room = need * 2;
  p = realloc(p, *room * unit);
  if (!p) abort();
  return p;
}

// ---- Heading ids, as slugify() and headingId() in markdown.js

static size_t utf8(const char *p, const char *end, uint32_t *code) {
  const unsigned char *s = (const unsigned char *)p;
  size_t left = end - p;
  if (s[0] < 0x80) return *code = s[0], 1;
  if (s[0] >= 0xC2 && s[0] < 0xE0 && left > 1) return *code = (s[0] & 31) << 6 | (s[1] & 63), 2;
  if (s[0] >= 0xE0 && s[0] < 0xF0 && left > 2) return *code = (s[0] & 15) << 12 | (s[1] & 63) << 6 | (s[2] & 63), 3;
  if (s[0] >= 0xF0 && left > 3) return *code = (s[0] & 7) << 18 | (s[1] & 63) << 12 | (s[2] & 63) << 6 | (s[3] & 63), 4;
  return *code = 0xFFFD, 1;
}

static size_t put_utf8(char *o, uint32_t c) {
  if (c < 0x80) return o[0] = c, 1;
  if (c < 0x800) return o[0] = 0xC0 | c >> 6, o[1] = 0x80 | (c & 63), 2;
  if (c < 0x10000) return o[0] = 0xE0 | c >> 12, o[1] = 0x80 | (c >> 6 & 63), o[2] = 0x80 | (c & 63), 3;
  return o[0] = 0xF0 | c >> 18, o[1] = 0x80 | (c >> 12 & 63), o[2] = 0x80 | (c >> 6 & 63), o[3] = 0x80 | (c & 63), 4;
}

static int is_alnum(unsigned char c) {
  return (unsigned)((c | 32) - 'a') < 26 || (unsigned)(c - '0') < 10;
}

// The last pair that starts at or before this character
static const unsigned *pair_at(const unsigned (*pairs)[2], size_t count, unsigned code) {
  size_t low = 0;
  while (count > 1) {
    size_t half = count / 2;
    if (pairs[low + half][0] <= code) low += half;
    count -= half;
  }
  return pairs[low];
}
#define PAIR(table, code) pair_at(table, sizeof(table) / sizeof(*table), code)

static size_t slug(const char *p, const char *end, char *o) {
  char *start = o;
  size_t spaces = 0; // written once something follows them
  int begun = 0;
  while (p < end) {
    unsigned char c = *p;
    if (c == '<') {
      const char *close = memchr(p, '>', end - p);
      if (close > p + 1) { p = close + 1; continue; }
    }
    if (c == '&') {
      const char *q = p + 1;
      while (q < end && (is_alnum(*q) || *q == '#')) q++;
      if (q > p + 1 && q < end && *q == ';') { p = q + 1; continue; }
    }
    if (c == ' ') {
      spaces += begun;
      p++;
      continue;
    }
    begun = 1;
    for (; spaces; spaces--) *o++ = '-';
    if (c < 0x80) {
      if (c >= 'A' && c <= 'Z') *o++ = c + 32;
      else if (is_alnum(c) || c == '_' || c == '-') *o++ = c;
      p++;
      continue;
    }
    uint32_t code;
    p += utf8(p, end, &code);
    const unsigned *lower = PAIR(LOWER, code), *letters;
    if (lower[0] == code) code = lower[1];
    letters = PAIR(LETTERS, code);
    if (code < 0x80 || (code >= letters[0] && code <= letters[1])) o += put_utf8(o, code);
  }
  return o - start;
}

size_t md_slug(const char *text, size_t size, char *out) { return slug(text, text + size, out); }

static Id *find_id(Markdown *m, const char *text, size_t size) { // there are 8 bytes more to read
  uint64_t h = size, part;
  for (size_t i = 0; i < size; i += 8) {
    memcpy(&part, text + i, 8);
    if (size - i < 8) part <<= 64 - 8 * (size - i);
    h = (h ^ part) * 0x9E3779B97F4A7C15u;
    h ^= h >> 32;
  }
  for (size_t i = h & (m->ids_room - 1);; i = (i + 1) & (m->ids_room - 1)) {
    Id *id = &m->ids[i];
    if (!id->text || (id->size == size && !memcmp(id->text, text, size))) return id;
  }
}

static void clear_ids(Markdown *m, size_t text_size) {
  // No more headings than a third of the bytes: "#\n" and a letter
  size_t need = 64;
  while (need < text_size / 8) need *= 2;
  if (need > m->ids_room) {
    free(m->ids);
    m->ids = calloc(m->ids_room = need, sizeof(Id));
  } else {
    for (size_t i = 0; i < m->ids_count; i++) m->ids[m->taken[i]] = (Id){0};
  }
  m->ids_count = m->names_size = 0;
  if (m->names_room < text_size * 8 + 4096) {
    free(m->names);
    m->names = malloc(m->names_room = text_size * 8 + 4096);
  }
}

static void add_id(Markdown *m, Id *at, const char *text, size_t size, int last) {
  char *copy = m->names + m->names_size;
  memcpy(copy, text, size);
  m->names_size += size;
  *at = (Id){copy, size, last};
  m->taken = grow(m->taken, &m->taken_room, m->ids_count + 1, sizeof(*m->taken));
  m->taken[m->ids_count] = at - m->ids;
  if (++m->ids_count * 2 < m->ids_room) return;
  Id *old = m->ids;
  size_t room = m->ids_room;
  m->ids = calloc(m->ids_room = room * 2, sizeof(Id));
  for (size_t i = 0, n = 0; i < room; i++) {
    if (!old[i].text) continue;
    Id *to = find_id(m, old[i].text, old[i].size);
    *to = old[i], m->taken[n++] = to - m->ids;
  }
  free(old);
}

// Writes the id of a heading with this content; the table must have room
static char *put_id(Markdown *m, const char *html, const char *end, char *o) {
  size_t size = (size_t)-1;
#if defined(__x86_64__) && !defined(NO_ASSEMBLY)
  if (md_level == AVX512_2 && end - html <= 64) size = md_slug_avx512(html, end - html, o);
#endif
  if (size == (size_t)-1) size = slug(html, end, o);
  if (!size) memcpy(o, "section", size = 7);
  Id *base = find_id(m, o, size);
  if (!base->text) {
    add_id(m, base, o, size, 0);
    return o + size;
  }
  int n = base->last;
  size_t full;
  do full = size + sprintf(o + size, "-%d", ++n);
  while (find_id(m, o, full)->text);
  base->last = n;
  add_id(m, find_id(m, o, full), o, full, 0);
  return o + full;
}

// ---- Links: `other.md#x` becomes `other.html#x`

static char *put_link(const char *p, const char *end, char *o) {
  size_t size = end - p;
  const char *q = p;
  while (q < end && (unsigned)((*q | 32) - 'a') < 26) q++;
  int external = size && (*p == '#' || (size > 1 && p[0] == '/' && p[1] == '/') || (q > p && q < end && *q == ':'));
  if (!external) {
    for (q = p; q + 3 <= end; q++) {
      if (memcmp(q, ".md", 3) || (q + 3 < end && q[3] != '#' && q[3] != '?')) continue;
      memcpy(o, p, q - p);
      o += q - p;
      memcpy(o, ".html", 5);
      o += 5;
      p = q + 3;
      break;
    }
  }
  memcpy(o, p, end - p);
  return o + (end - p);
}

static void add_link(Markdown *m, const char *at, size_t size, int is_href) {
  m->links = grow(m->links, &m->links_room, m->links_count + 1, sizeof(MdLink));
  m->links[m->links_count++] = (MdLink){at - m->out, size, is_href};
}
static int has_defines(Markdown *m) {
  if (!m->defines) m->defines = 1 + (find_text(m->text, m->end - m->text, "]:", 2) != NULL);
  return m->defines == 2;
}

// ---- The fast converter
//
// It writes HTML that is minified, and keeps where the links are.


// Special: what the converter has to look at. Also a space after a space, and
// the point of `www.`
static const unsigned char SPECIAL[256] = {
  [0] = 1, ['\t'] = 1, ['\n'] = 1, ['\r'] = 1, ['!'] = 1, ['"'] = 1, ['&'] = 1, ['*'] = 1,
  [':'] = 1, ['<'] = 1, ['>'] = 1, ['@'] = 1, ['['] = 1, ['\\'] = 1, [']'] = 1, ['_'] = 1,
  ['`'] = 1, ['|'] = 1, ['~'] = 1,
};

static void find_special(const char *p, size_t size, uint64_t *bits) {
#if defined(__x86_64__) && !defined(NO_ASSEMBLY)
  if (md_level >= AVX512) return md_index_avx512(p, size, bits);
  if (md_level == AVX2) return md_index_avx2(p, size, bits);
#elif defined(__aarch64__) && !defined(NO_ASSEMBLY)
  if (md_level == NEON) return md_index_neon(p, size, bits);
#endif
  uint64_t before = 0, w1 = 0, w2 = 0;
  for (size_t i = 0; i < size; i += 64) {
    uint64_t x = 0, spaces = 0, ws = 0, points = 0;
    for (int j = 0; j < 64; j++) {
      x |= (uint64_t)SPECIAL[(unsigned char)p[i + j]] << j;
      spaces |= (uint64_t)(p[i + j] == ' ') << j;
      ws |= (uint64_t)(p[i + j] == 'w') << j;
      points |= (uint64_t)(p[i + j] == '.') << j;
    }
    bits[i / 64] = x | (spaces & (spaces << 1 | before)) | (points & (ws << 1 | w1) & (ws << 2 | w2));
    before = spaces >> 63;
    w1 = ws >> 63;
    w2 = ws >> 62;
  }
}

typedef struct { const char *text; const uint64_t *bits; } In;

// Copies up to the next special byte; returns how many
static inline __attribute__((always_inline)) size_t copy(const In *in, const char *p, char *o) {
  size_t at = p - in->text, word = at / 64, n;
  uint64_t x = in->bits[word] >> (at & 63);
  if (__builtin_expect(x != 0, 1)) {
    n = __builtin_ctzll(x);
  } else {
    n = 64 - (at & 63);
    while (!(x = in->bits[++word])) n += 64;
    n += __builtin_ctzll(x);
  }
  size_t i = 0;
  do memcpy(o + i, p + i, 32); while ((i += 32) < n);
  return n;
}

#define PUT(s) (memcpy(o, s, sizeof(s) - 1), o += sizeof(s) - 1)

static inline char *put_escaped(char *o, char c) {
  switch (c) {
    case '&': PUT("&amp;"); break;
    case '<': PUT("&lt;"); break;
    case '>': PUT("&gt;"); break;
    case '"': PUT("&quot;"); break;
    default: *o++ = c;
  }
  return o;
}

static int is_letter_before(const char *p) { // the character that ends before p
  return is_alnum(p[-1]) || ((p[-1] & 0xC0) == 0x80 && (unsigned char)p[-2] == 0xC3);
}
static int is_letter_after(const char *p) {
  return is_alnum(p[0]) || (unsigned char)p[0] == 0xC3;
}
static const unsigned char LINK[256] = {
  ['0' ... '9'] = 1, ['A' ... 'Z'] = 1, ['a' ... 'z'] = 1, ['/'] = 1, [':'] = 1, ['.'] = 1, ['-'] = 1, ['_'] = 1,
  ['?'] = 1, ['='] = 1, ['#'] = 1, ['%'] = 1, ['+'] = 1, [','] = 1, [';'] = 1, ['@'] = 1, ['~'] = 1, ['!'] = 1, ['$'] = 1,
};
static int is_link_char(unsigned char c) { return LINK[c]; }

// Not ASCII, and for sure no space: an accent, an emoji, a dash, a quote
static int is_wide(const char *p) {
  unsigned char c = p[0], d = p[1];
  return (c >= 0xC3 && c < 0xE1) || c >= 0xF0 || (c == 0xE2 && (d > 0x81 || (d == 0x80 && (unsigned char)p[2] >= 0x90 && (unsigned char)p[2] < 0xA7)));
}
static int is_wide_before(const char *p, const char *start) {
  const char *q = p;
  while (q > start && ((unsigned char)*--q & 0xC0) == 0x80);
  return q < p && is_wide(q);
}

// The end of `https://…` in a text, as md4c sees it: p is at the `:`. NULL: not sure.
static const char *address_end(const char *p) {
  static const struct { char start, between, last; const char *inside, *anywhere; int least; } PARTS[] = {
    {0, '.', 0, ".-_", "", 2}, {'/', '/', '/', "/._", "+-", 0}, {'?', '&', 0, "&.-+_=", "", 1}, {'#', 0, 0, ".-+_", "", 1},
  };
#define ANY(c, set) ((c) && strchr(set, c))
  const char *start = p;
  p += 3;
  for (int i = 0; i < 4; i++) {
    int parts = 0, size = 0;
    if (PARTS[i].start) {
      if (*p != PARTS[i].start || (PARTS[i].least && !is_alnum(p[1]))) continue;
      p++;
    }
    for (;; p++) {
      if (is_alnum(*p) || ANY(*p, PARTS[i].anywhere)) {
        parts += !parts;
        size++;
      } else if (size && *p && *p == PARTS[i].between && (is_alnum(p[1]) || ANY(p[1], PARTS[i].anywhere))) {
        parts++;
        size = 0;
      } else if (ANY(*p, PARTS[i].inside) && is_alnum(p[-1]) && is_alnum(p[1])) {
        size++;
      } else {
        break;
      }
    }
    if (PARTS[i].last && *p == PARTS[i].last) p++;
    if (parts < PARTS[i].least) return NULL;
  }
  if (p[1] == '(' && ANY(*p, ".-_/&=+")) return NULL; // it goes on
  if (*p == ';' && memchr(start, '&', p - start)) return NULL; // `&amp;`
  return *p == ' ' || *p == '\n' || ANY(*p, ")}].!?,;") ? p : NULL;
#undef ANY
}

typedef enum { IN_LINE, IN_QUOTE, IN_CELL, IN_HEADING } Place;

static int is_text_start(const char *p);

// After the end of a line: where its paragraph goes on, or NULL. Spaces there
// mean nothing.
static const char *next_text(const char *p, const char *end) {
  for (p++; p < end && *p == ' ';) p++;
  return p < end && is_text_start(p) ? p : NULL;
}

// Text up to the end of a paragraph, a line of a quote, a cell (at `|`) or a link's text (at `stop`).
// Emphasis has to end where it began. NULL: not sure.
static const char *inline_text(Markdown *m, const In *in, const char *p, const char *stop, Place place, char **out) {
  char *o = *out;
  const char *start = p;
  char open[2]; // the character for <em>, the next one for <strong>
  int depth = 0;
  for (;;) {
    size_t n = copy(in, p, o);
    p += n;
    o += n;
    char c = *p;
    switch (c) {
      case '\n': {
        const char *next = place == IN_LINE ? next_text(p, m->end) : NULL;
        if (!next) goto end;
        if (p[-1] == ' ') return UNSURE;
        *o++ = ' ';
        start = p = next;
        break;
      }
      case '|':
        if (place != IN_CELL) { *o++ = c; p++; break; }
        goto end;
      case ' ': // after another one
        if (place == IN_HEADING) return UNSURE; // the id counts them
        p++;
        break;
      case '.': // after `ww`: an address is a link too
        if (p - start >= 3 && p[-3] == 'w' && (p - start == 3 || p[-4] != '/')) return UNSURE;
        *o++ = c;
        p++;
        break;
      case ']':
        if (p == stop) goto end;
        *o++ = c;
        p++;
        break;
      case '~': { // about: `~80 %`. No strikethrough can end here.
        char before = p > start ? p[-1] : ' ';
        if (before != ' ' && before != '(' && before != '*') return UNSURE;
        if (!is_alnum(p[1])) return UNSURE;
        *o++ = c;
        p++;
        break;
      }
      case '<': // no tag: `a < b`, `<0.3%`. With a `>` it may be an address.
        if (p[1] != ' ' && (unsigned)(p[1] - '0') > 9) return UNSURE;
        for (const char *q = p; *q != '\n'; q++) if (*q == '>') return UNSURE;
        o = put_escaped(o, c);
        p++;
        break;
      case '@': // no address
        if (!stop && p > start && !strchr(" ([\"", p[-1])) return UNSURE;
        *o++ = c;
        p++;
        break;
      case '"':
      case '>':
        o = put_escaped(o, c);
        p++;
        break;
      case ':':
        if (p[1] == '/' && p[2] == '/' && !stop) { // an address on its own
          const char *from = p;
          while (from > start && is_alnum(from[-1])) from--;
          size_t size = p - from;
          if ((size != 5 || memcmp(from, "https", 5)) && (size != 4 || memcmp(from, "http", 4))) return UNSURE;
          if (from > start && from[-1] != ' ' && from[-1] != '(') return UNSURE;
          const char *to = address_end(p);
          if (!to) return UNSURE;
          o -= size;
          PUT("<a href=\"");
          char *at = o;
          for (const char *q = from; q < to; q++) o = put_escaped(o, *q);
          size = o - at;
          add_link(m, at, size, 1);
          PUT("\">");
          memcpy(o, at, size);
          o += size;
          PUT("</a>");
          p = to;
          break;
        }
        if (stop && p[1] == '/' && p[2] == '/' && !address_end(p)) return UNSURE; // `[http://](x)` is no link
        *o++ = c;
        p++;
        break;
      case '!':
        if (p[1] == '[') { // an image, with a plain description
          const char *alt = p + 2, *close = alt;
          for (; *close != ']'; close++) {
            if (is_alnum(*close) || (*close & 0x80) || (*close && strchr("-.,()/'+=", *close))) continue;
            if ((*close == '_' || *close == ' ') && is_alnum(close[-1]) && is_alnum(close[1])) continue;
            return UNSURE;
          }
          const char *url = close + 2, *q = url;
          if (stop || close[1] != '(' || find_text(alt, close - alt, "ww.", 3)) return UNSURE;
          while (is_link_char(*q)) q++;
          if (*q != ')' || q == url) return UNSURE;
          PUT("<img src=\"");
          add_link(m, o, q - url, 0);
          memcpy(o, url, q - url);
          o += q - url;
          PUT("\" alt=\"");
          memcpy(o, alt, close - alt);
          o += close - alt;
          PUT("\">");
          p = q + 1;
          break;
        }
        *o++ = c;
        p++;
        break;
      case '_':
        if (p > start && is_alnum(p[-1]) && is_alnum(p[1])) { // snake_case
          *o++ = c;
          p++;
          break;
        }
        goto emphasis;
      case '&':
        if (p[1] != ' ') return UNSURE;
        o = put_escaped(o, c);
        p++;
        break;
      case '`': {
        const char *q = p + 1;
        if (*q == '`' || *q == ' ') return UNSURE;
        while (*q != '`' && (*q != '\n' || (place == IN_LINE && q > p + 1 && q[-1] != ' ' && next_text(q, m->end)))) q++;
        if (*q != '`' || q[1] == '`') return UNSURE;
        if (stop && q > stop) return UNSURE;
        PUT("<code>");
        for (p++; p < q; p++) {
          if (*p == '\t' || *p == '\r' || !*p || (place == IN_CELL && (*p == '|' || *p == '\\'))) return UNSURE;
          if (*p == ' ' && p[-1] == ' ') {
            if (place == IN_HEADING) return UNSURE;
            continue;
          }
          if (*p == '\n') {
            p = start = next_text(p, m->end);
            *o++ = ' ';
            if (p == q) break;
          }
          o = put_escaped(o, *p);
        }
        PUT("</code>");
        p++;
        break;
      }
      emphasis:
      case '*': {
        int strong = p[1] == c;
        char kind = strong ? c + 1 : c;
        const char *next = p + 1 + strong;
        if (*next == '*' || *next == '_' || (p > start && (p[-1] == '*' || p[-1] == '_'))) return UNSURE;
        int after_text = p > start && (is_letter_before(p) || strchr("`.,;:!?)%\"", p[-1]) || is_wide_before(p, start));
        int before_text = is_letter_after(next) || *next == '`' || *next == '(' || *next == '"';
        int can_open = before_text || *next == '[' || is_wide(next);
        if (depth && open[depth - 1] == kind) {
          if (!after_text || before_text) return UNSURE;
          // Of the others, only general punctuation such as a dash
          if ((unsigned char)*next >= 0x80 && memcmp(next, "\xE2\x80", 2)) return UNSURE;
          if (!memcmp(next, "\xE2\x80", 2) && (unsigned char)next[2] < 0x90) return UNSURE;
          depth--;
          if (strong) PUT("</strong>");
          else PUT("</em>");
        } else {
          if (!can_open || (p > start && p[-1] != ' ' && p[-1] != '(')) return UNSURE;
          if (depth == 2 || (depth && open[0] == kind)) return UNSURE;
          open[depth++] = kind;
          if (strong) PUT("<strong>");
          else PUT("<em>");
        }
        p = next;
        break;
      }
      case '[': {
        if (stop) return UNSURE;
        const char *close = p + 1;
        while (*close != ']' && *close != '[' && (*close != '\n' || (place == IN_LINE && next_text(close, m->end)))) close++;
        if (*close != ']' || close == p + 1 || memchr(p, '\\', close - p)) return UNSURE;
        if (close[1] != '(') { // no link, unless there is an address for that name
          if (has_defines(m) || close[1] == '[' || close == p + 2) return UNSURE; // `[x]`: a task
          if (memchr(p, '`', close - p)) return UNSURE; // that `]` may be in code, and not the end
          *o++ = c;
          p++;
          break;
        }
        const char *url = close + 2, *q = url;
        while (is_link_char(*q)) q++;
        if (*q != ')' || q == url) return UNSURE;
        PUT("<a href=\"");
        char *at = o;
        o = put_link(url, q, o);
        add_link(m, at, o - at, 1);
        PUT("\">");
        if (inline_text(m, in, p + 1, close, place, &o) != close) return UNSURE;
        PUT("</a>");
        p = q + 1;
        break;
      }
      case '\\':
        if (!p[1] || !strchr("*_.-()#+>[]~`\"'&<!$%", p[1])) return UNSURE;
        o = put_escaped(o, p[1]);
        p += 2;
        break;
      default: // control characters
        return UNSURE;
    }
  }
end:
  if (depth) return UNSURE;
  *out = o;
  return p;
}

// Whether text can start here, and not some other block
static int is_text_start(const char *p) {
  unsigned char c = *p;
  if (is_alnum(c)) {
    if (c > '9') return 1;
    do p++; while ((unsigned)(*p - '0') < 10);
    return *p != '.' && *p != ')';
  }
  if (c >= 0x80) return 1;
  if (c == '*' || c == '_') return p[1] != ' ' && p[1] != '\n' && p[1] != '\t';
  if (c == '`') return p[1] != '`';
  if (c == '!') return p[1] == '[';
  return c == '[' || c == '(' || c == '"' || c == '\'' || c == '.' || c == ',' || c == '/' || c == '$' || c == '%';
}

// Size of `- `, `* ` or `12. ` here, or 0
static int list_marker(const char *p) {
  if ((*p == '-' || *p == '*') && p[1] == ' ') return 2;
  int n = 0;
  while ((unsigned)(p[n] - '0') < 10) n++;
  return n && p[n] == '.' && p[n + 1] == ' ' ? n + 2 : 0;
}

// A list whose markers are `indent` spaces from the start of the line, and the
// lists in it. NULL: not sure.
static const char *list(Markdown *m, const In *in, const char *p, const char *end, int indent, char **out) {
  char *o = *out, c = p[indent];
  int marker = list_marker(p + indent), ordered = is_alnum(c);
  if (indent > 12) return UNSURE;
  if (!ordered) {
    PUT("<ul> ");
  } else if (c == '1' && marker == 3) {
    PUT("<ol> ");
  } else {
    if (c == '0' || marker > 8 || indent) return UNSURE;
    PUT("<ol start=\"");
    memcpy(o, p, marker - 2);
    o += marker - 2;
    PUT("\"> ");
  }
  while (p < end) {
    int spaces = 0;
    while (p[spaces] == ' ') spaces++;
    if (spaces < indent) break; // of the list around this one, if any
    if (spaces > indent || !(marker = list_marker(p + indent))) {
      if (spaces == 0 && *p == '\n') break;
      return UNSURE;
    }
    p += indent;
    if (ordered ? !is_alnum(*p) : *p != c) return UNSURE; // another list
    p += marker;
    if (*p == '[' && (p[1] == ' ' || (p[1] | 32) == 'x') && p[2] == ']' && p[3] == ' ') {
      PUT("<li class=\"task-list-item\"><input type=\"checkbox\" class=\"task-list-item-checkbox\" disabled");
      if (p[1] != ' ') PUT(" checked");
      *o++ = '>';
      p += 4;
    } else {
      PUT("<li>");
    }
    if (!is_text_start(p)) return UNSURE;
    if (!(p = inline_text(m, in, p, NULL, IN_LINE, &o)) || p[-1] == ' ') return UNSURE;
    p++;
    spaces = 0;
    while (p + spaces < end && p[spaces] == ' ') spaces++;
    if (spaces == indent + marker && list_marker(p + spaces)) {
      if (!(p = list(m, in, p, end, spaces, &o))) return UNSURE;
    }
    PUT("</li> ");
  }
  if (ordered) PUT("</ol> ");
  else PUT("</ul> ");
  *out = o;
  return p;
}

// What a list can go on with after an empty line
static int may_be_marker(const char *p) {
  if (*p == '-' || *p == '*' || *p == '+') return p[1] == ' ' || p[1] == '\t' || p[1] == '\n';
  int n = 0;
  while ((unsigned)(p[n] - '0') < 10) n++;
  return n && (p[n] == '.' || p[n] == ')');
}

// One block, from its first line. NULL: not sure.
static const char *block(Markdown *m, const In *in, const char *p, const char *end, char **out) {
  char *o = *out;
  char c = *p;
  if (c == '#') {
    int level = 1;
    while (p[level] == '#') level++;
    p += level;
    if (level > 6 || p[0] != ' ' || p[1] == ' ' || p[1] == '\n' || p[1] == '#') return UNSURE;
    p++;
    PUT("<h");
    *o++ = '0' + level;
    PUT(" id=\"");
    // The id comes first and is made of the content: write that further on
    size_t link = m->links_count;
    char *content = o + 2 * (memchr(p, '\n', end - p) - (void *)p) + 64, *tail = content;
    if (!(p = inline_text(m, in, p, NULL, IN_HEADING, &tail))) return UNSURE;
    if (p[-1] == ' ' || p[-1] == '#') return UNSURE;
    o = put_id(m, content, tail, o);
    PUT("\">");
    if (o > content) return UNSURE;
    memmove(o, content, tail - content);
    for (; link < m->links_count; link++) m->links[link].at -= content - o;
    o += tail - content;
    PUT("</h");
    *o++ = '0' + level;
    PUT("> ");
  } else if (c == '-' && p[1] == '-' && p[2] == '-') {
    while (*p == '-') p++;
    if (*p != '\n') return UNSURE;
    PUT("<hr> ");
  } else if (list_marker(p)) {
    if (!(p = list(m, in, p, end, 0, &o))) return UNSURE;
    if (p < end && *p != '\n') return UNSURE;
    while (p < end && *p == '\n') p++;
    // The list may go on, with other spacing
    if (p < end && (*p == ' ' || *p == '\t' || may_be_marker(p))) return UNSURE;
  } else if (c == '>') {
    PUT("<blockquote> <p>");
    for (;;) {
      if (p[1] != ' ' || !is_text_start(p + 2)) return UNSURE;
      if (!(p = inline_text(m, in, p + 2, NULL, IN_QUOTE, &o)) || p[-1] == ' ') return UNSURE;
      p++;
      if (p >= end || *p != '>') break;
      *o++ = ' ';
    }
    if (p < end && *p != '\n') return UNSURE;
    PUT("</p> </blockquote> ");
  } else if (c == '`' && p[1] == '`') {
    if (p[2] != '`' || p[3] == '`') return UNSURE;
    p += 3;
    PUT("<pre><code");
    if (*p != '\n') {
      PUT(" class=\"language-");
      while (is_alnum(*p) || *p == '-' || *p == '+' || *p == '#') *o++ = *p++;
      if (*p != '\n') return UNSURE;
      PUT("\"");
    }
    *o++ = '>';
    for (p++;; ) {
      if (p >= end) return UNSURE;
      const char *q = p;
      while (*q == ' ') q++;
      if (!memcmp(q, "```", 3)) {
        if (q > p) return UNSURE; // a fence may be indented
        break;
      }
      for (;;) {
        size_t n = copy(in, p, o);
        p += n;
        o += n;
        char d = *p++;
        if (!d || d == '\r' || d == '\t') return UNSURE;
        o = put_escaped(o, d);
        if (d == '\n') break;
      }
    }
    if (p[3] != '\n') return UNSURE;
    p += 4;
    PUT("</code></pre> ");
  } else if (c == '|') {
    int columns = 0;
    PUT("<table> <thead> ");
    for (int row = 0; p < end && *p == '|'; row++) {
      int cells = 0;
      p++;
      if (row == 1) {
        while (*p != '\n') {
          while (*p == ' ') p++;
          if (*p != '-') return UNSURE;
          while (*p == '-') p++;
          while (*p == ' ') p++;
          if (*p++ != '|') return UNSURE;
          cells++;
        }
        p++;
        if (cells != columns) return UNSURE;
        if (*p != '|') return UNSURE;
        PUT("<tbody> ");
        continue;
      }
      PUT("<tr> ");
      while (*p != '\n') {
        while (*p == ' ') p++;
        if (row) PUT("<td>");
        else PUT("<th>");
        if (*p != '|' && (!(p = inline_text(m, in, p, NULL, IN_CELL, &o)) || *p != '|')) return UNSURE;
        while (o[-1] == ' ') o--;
        if (row) PUT("</td> ");
        else PUT("</th> ");
        p++;
        cells++;
      }
      p++;
      PUT("</tr> ");
      if (row == 0) {
        PUT("</thead> ");
        columns = cells;
        if (*p != '|') return UNSURE;
      } else if (cells != columns) {
        return UNSURE;
      }
    }
    PUT("</tbody> </table> ");
    if (p < end && *p != '\n') return UNSURE;
  } else {
    PUT("<p>");
    if (!is_text_start(p)) return UNSURE;
    if (!(p = inline_text(m, in, p, NULL, IN_LINE, &o)) || p[-1] == ' ') return UNSURE;
    if (++p < end && *p != '\n') return UNSURE;
    PUT("</p> ");
  }
  *out = o;
  return p;
}

// ---- Blocks that the fast one is not sure of: md4c makes only those
//
// Such a part ends where a line follows an empty one, starts at the left, and is no
// list item: then nothing of what came before is open. But for code between fences
// and some HTML, which can have empty lines: those are passed here.

static const char *line_end(const char *p, const char *end) {
  const char *q = memchr(p, '\n', end - p);
  return q ? q : end;
}

// After the fence that ends the code which starts here, or `end`; NULL: no fence
static const char *past_fence(const char *p, const char *end) {
  char c = *p;
  size_t size = 0;
  while (p[size] == c) size++;
  const char *line = line_end(p, end);
  if ((c != '`' && c != '~') || size < 3 || (c == '`' && memchr(p + size, '`', line - p - size))) return NULL;
  while (line < end) {
    p = line + 1, line = line_end(p, end);
    size_t n = 0;
    while (n < 4 && *p == ' ') n++, p++;
    if (n > 3) continue;
    for (n = 0; p[n] == c;) n++;
    if (n < size) continue;
    for (p += n; p < line && (*p == ' ' || *p == '\t');) p++;
    if (p == line) return line < end ? line + 1 : end;
  }
  return end;
}

// The same for HTML that goes on after empty lines: a comment, <pre>…
static const char *past_html(const char *p, const char *end) {
  static const char *const NAMES[] = {"script", "pre", "style", "textarea"};
  const char *close = NULL, *line = line_end(p, end), *found = NULL;
  if (!memcmp(p, "<!--", 4)) close = "-->"; // in `<!-->` too
  else if (!memcmp(p, "<?", 2)) close = "?>";
  else if (!memcmp(p, "<!", 2) && !(p[2] & 0x80)) close = ">"; // also <![CDATA[
  if (close) {
    found = find_text(p, end - p, close, strlen(close));
  } else {
    int is_one = 0;
    for (int i = 0; i < 4; i++) is_one |= !strncasecmp(p + 1, NAMES[i], strlen(NAMES[i]));
    if (!is_one) return NULL;
    for (const char *q = p; !found && (q = find_text(q, end - q, "</", 2)); q += 2) {
      for (int i = 0; i < 4; i++) if (!strncasecmp(q + 2, NAMES[i], strlen(NAMES[i])) && q[2 + strlen(NAMES[i])] == '>') found = q;
    }
  }
  if (!found) return end;
  line = line_end(found, end);
  return line < end ? line + 1 : end;
}

static int has_fence(const char *p, const char *end) {
  return find_text(p, end - p, "```", 3) || find_text(p, end - p, "~~~", 3);
}

// How far the text of this line is from the left
static size_t indent_of(const char **p) {
  size_t n = 0;
  for (; **p == ' ' || **p == '\t'; (*p)++) n = **p == '\t' ? (n | 3) + 1 : n + 1;
  return n;
}

// The same for code in a list item, where a fence left open is not sure: NULL
static const char *past_inner_fence(const char *p, const char *end, size_t indent, size_t item) {
  char c = *p;
  size_t size = 0;
  while (p[size] == c) size++;
  const char *line = line_end(p, end);
  if (c == '`' && memchr(p + size, '`', line - p - size)) return NULL;
  while (line < end) {
    p = line + 1, line = line_end(p, end);
    size_t n = indent_of(&p), more = 0;
    if (p >= line) continue;
    if (n < item) return NULL;
    while (p[more] == c) more++;
    if (n == indent && more >= size && p + more == line) return line < end ? line + 1 : end;
  }
  return NULL;
}

static const char *part_end(const char *p, const char *end) { // NULL: not sure
  size_t item = 0; // where the text of the outermost list item starts
  int after_empty = 1, in_html = 0;
  for (const char *start = p; p < end;) {
    const char *line = line_end(p, end), *text = p;
    size_t n = indent_of(&text);
    if (text >= line) { p = line + 1, after_empty = 1, in_html = 0; continue; }
    int is_marker = may_be_marker(text);
    if (after_empty && !n && p > start && !is_marker) return p;
    if (n < item && !is_marker) {
      if (!after_empty) return NULL; // it may still be in the item
      item = 0;
    }
    if ((is_marker || *text == '>') && has_fence(text, line)) return NULL;
    if (n >= (item ? item : 4)) { // in the item, or code
      // In a text, md4c takes it as HTML however far in it is
      if ((item || !after_empty) && *text == '<') {
        if (past_html(text, end)) return NULL;
        in_html = 1;
      }
      if (item && (!memcmp(text, "```", 3) || !memcmp(text, "~~~", 3))) {
        if (in_html || !(p = past_inner_fence(text, end, n, item))) return NULL;
      } else {
        p = line + 1;
      }
      after_empty = 0;
      continue;
    }
    if (is_marker) {
      if (!after_empty && !item && p > start) return NULL; // it may be text
      size_t size = 1, spaces = 0;
      if ((unsigned)(*text - '0') < 10) while (text[size - 1] != '.' && text[size - 1] != ')') size++;
      while (text[size + spaces] == ' ') spaces++;
      const char *inner = text + size + spaces;
      if (*inner == '\t') return NULL;
      if (*inner == '<' && past_html(inner, end)) return NULL;
      if (*inner == '\n' || spaces > 4) spaces = 1;
      if (spaces) item = n + size + spaces;
      else if (item) return NULL; // `3.14`
    } else {
      const char *past = past_fence(text, end);
      if (!past && *text == '<') past = past_html(text, end);
      if (past) {
        if (in_html || (!after_empty && memchr(start, '|', text - start))) return NULL; // or a row of a table
        p = past, item = 0, after_empty = 0;
        continue;
      }
      if (*text == '<') in_html = 1;
    }
    p = line + 1, after_empty = 0;
  }
  return end;
}

static size_t from_md4c(Markdown *m, const char *text, size_t size, char *out);

// That part, minified, with its links. 0: it leaves something open.
static int complete_part(Markdown *m, const char *p, const char *stop, char **out) {
  m->part = grow(m->part, &m->part_room, MD_ROOM(stop - p), 1);
  Str html = {m->part, from_md4c(m, p, stop - p, m->part)};
  if (html.n == (size_t)-1 || place_at_end(html) != IN_TEXT) return 0;
  size_t n = minify_html(html, *out);
  if (!n) return 1;
  Str rest = {*out, n};
  int is_href;
  for (const char *at; (at = next_link(rest, &is_href));) {
    rest = from(rest, at - rest.p);
    const char *close = memchr(rest.p, '"', rest.n);
    if (!close || has_space((Str){at, close - at})) return 0;
    add_link(m, at, close - at, is_href);
    rest = from(rest, close - at);
  }
  *out += n;
  *(*out)++ = ' ';
  return 1;
}

size_t md_fast(Markdown *m, const char *text, size_t size, char *out) {
  const char *p = text, *end = text + size;
  char *o = out;
  m->bits = grow(m->bits, &m->bits_room, size / 64 + 16, sizeof(uint64_t));
  find_special(text, size + 1, m->bits);
  clear_ids(m, size);
  m->out = out;
  m->links_count = 0;
  m->text = text, m->end = end, m->defines = 0;
  In in = {text, m->bits};
  m->parts = 0;
  while (p < end) {
    if (*p == '\n') { p++; continue; }
    size_t links = m->links_count;
    const char *next = block(m, &in, p, end, &o);
    if (!next) {
      // Addresses for `[name]` can be anywhere, and a \r ends lines too
      if (!m->parts++ && (has_defines(m) || memchr(text, '\r', size))) return NO;
      m->links_count = links;
      if (!(next = part_end(p, end)) || !complete_part(m, p, next, &o)) return NO;
    }
    p = next;
  }
  return o > out ? o - out - 1 : 0;
}

// ---- The complete one: md4c, then what md4w.js does after it

static void collect(const MD_CHAR *text, MD_SIZE size, void *data) {
  Markdown *m = data;
  m->raw = grow(m->raw, &m->raw_room, m->raw_size + size + 16, 1); // and zeros to look ahead in
  memcpy(m->raw + m->raw_size, text, size);
  m->raw_size += size;
}

static int is_space(char c) {
  return c == ' ' || (c >= 9 && c <= 13);
}

// `~3 W → ~$5`: no strikethrough next to a space
static void fix_strikethrough(Markdown *m, const char *text, size_t size) {
  if (!strstr(m->raw, "<del>") || find_text(text, size, "<del", 4)) return;
  char *o = m->raw;
  const char *p = m->raw, *open;
  while ((open = strstr(p, "<del>"))) {
    const char *inner = open + 5, *close = strstr(inner, "</del>");
    if (!close) break;
    memmove(o, p, open - p);
    o += open - p;
    int kept = close > inner && !is_space(*inner) && !is_space(close[-1]);
    char mark[2 + 80] = "~~";
    size_t n = 0, letters = 0;
    while (inner + n < close && inner[n] != '<' && inner[n] != '&') {
      if ((inner[n] & 0xC0) != 0x80 && ++letters > 20) break;
      n++;
    }
    memcpy(mark + 2, inner, n);
    int marks = find_text(text, size, mark, n + 2) ? 2 : 1;
    const char *before = kept ? "<del>" : &"~~"[2 - marks], *after = kept ? "</del>" : &"~~"[2 - marks];
    memcpy(o, before, strlen(before));
    o += strlen(before);
    memmove(o, inner, close - inner);
    o += close - inner;
    memcpy(o, after, strlen(after));
    o += strlen(after);
    p = close + 6;
  }
  size_t rest = m->raw + m->raw_size - p;
  memmove(o, p, rest + 1);
  m->raw_size = o + rest - m->raw;
}

// What md4c makes of the whole page or a part of it. (size_t)-1: that leaves
// something open which changes the next part.
static size_t from_md4c(Markdown *m, const char *text, size_t size, char *out) {
  m->raw_size = 0;
  if (md_html(text, size, collect, m,
              MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS | MD_FLAG_PERMISSIVEAUTOLINKS, 0)) {
    abort();
  }
  collect("", 0, m);
  memset(m->raw + m->raw_size, 0, 16);
  fix_strikethrough(m, m->text, m->end - m->text);
  const char *p = m->raw, *end = p + m->raw_size, *stop;
  char *o = out;
  int in_link = 0, after_link = 0, link_is_auto = 0, in_cell = 0;
  while (p < end) {
    const char *q = p;
    while (q < end && *q != '<' && !(in_cell && *q == '\\')) q++;
    memcpy(o, p, q - p);
    o += q - p;
    p = q;
    if (p == end) break;
    if (*p == '\\') {
      if (p[1] == '|') p++; // still escaped in the code of a table
      *o++ = *p++;
    } else if (p[1] == 'h' && p[3] == 1 && (stop = strstr(p, ((char[]){'<', '/', 'h', p[2], '>', 0})))) {
      const char *content = p + 5;
      memcpy(o, p, 3);
      o += 3;
      PUT(" id=\"");
      o = put_id(m, content, stop, o);
      PUT("\">");
      p = content;
    } else if (p[1] == 'a' && (p[2] == 1 || p[2] == ' ') && !memcmp(p + 3, "href=\"", 6) && *(stop = p + 9 + strcspn(p + 9, "\"<")) == '"') {
      // \x01: of Markdown, and that is always closed. Of HTML, maybe not
      int is_own = p[2] == 1;
      if (is_own && (in_link || (after_link && !memcmp(strchr(strchr(stop, '>'), '<'), "</a", 3)))) { // an address in the text of a link
        link_is_auto = 1, after_link = 0;
        p = strchr(stop, '>') + 1;
        continue;
      }
      PUT("<a href=\"");
      o = put_link(p + 9, stop, o);
      p = stop;
      if (is_own) in_link = 1;
      else after_link = 1; // until the next tag
      continue;
    } else if (!memcmp(p, "</a\x01>", 5)) {
      p += 5;
      if (link_is_auto) { link_is_auto = 0; continue; }
      PUT("</a>");
      in_link = 0;
    } else {
      if (!memcmp(p, "<td", 3) || !memcmp(p, "<th", 3)) in_cell = p[3] == '>' || p[3] == ' ';
      else if (!memcmp(p, "</t", 3)) in_cell = 0;
      *o++ = *p++;
    }
    after_link = 0;
  }
  return in_cell && text + size < m->end ? (size_t)-1 : (size_t)(o - out);
}

size_t md_complete(Markdown *m, const char *text, size_t size, char *out) {
  clear_ids(m, size);
  m->text = text, m->end = text + size;
  return from_md4c(m, text, size, out);
}
