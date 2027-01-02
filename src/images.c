// images.c: makes images small, as the plugin does with sharp: PNG, JPEG and a
// WebP version of both. libwebp makes the WebP. The JPEG and PNG encoders are
// below, on top of libdeflate for PNG. stb_image reads the originals.
//
// Quality is the plugin's: 85 for JPEG, 75 for WebP. But PNG only loses colours
// when that cannot be seen, and a file that would not get smaller stays.
#include "images.h"
#include "../vendor/libdeflate/libdeflate.h"
#include "../vendor/libwebp/src/webp/encode.h"
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 32768
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#ifdef __ARM_NEON
// Sums of a broken JPEG may not fit. They wrap around, as with SSE2, where C
// leaves that undefined for the signed ones of arm_neon.h.
#include <arm_neon.h>
#define WRAPPING(f, bits, a, b) vreinterpretq_s##bits##_u##bits(f##_u##bits(vreinterpretq_u##bits##_s##bits(a), vreinterpretq_u##bits##_s##bits(b)))
#define vaddq_s16(a, b) WRAPPING(vaddq, 16, a, b)
#define vsubq_s16(a, b) WRAPPING(vsubq, 16, a, b)
#define vaddq_s32(a, b) WRAPPING(vaddq, 32, a, b)
#define vsubq_s32(a, b) WRAPPING(vsubq, 32, a, b)
#define vmlal_s16(sum, a, b) vaddq_s32(sum, vmull_s16(a, b))
#endif
#include "../vendor/stb/stb_image.h"
#undef vaddq_s16
#undef vsubq_s16
#undef vaddq_s32
#undef vsubq_s32
#undef vmlal_s16
#pragma GCC diagnostic pop

// What a palette may lose, as a mean of squares for each colour: to have 256
// colours instead of all, and to have fewer than 256
#ifndef MOST_LOST
#define MOST_LOST 14
#define MOST_LOST_MORE 4
#endif
#define MOST_PIXELS 200000000 // of an image: more would take gigabytes

typedef struct { uint8_t *p; size_t n, room; int failed; } Out;

static void put(Out *o, const void *p, size_t n) {
  if (o->failed) return;
  if (o->n + n > o->room) {
    size_t room = (o->n + n) * 2 + 1024;
    uint8_t *more = realloc(o->p, room);
    if (!more) { o->failed = 1; return; }
    o->p = more, o->room = room;
  }
  if (n) memcpy(o->p + o->n, p, n);
  o->n += n;
}
static void put8(Out *o, int c) { uint8_t b = c; put(o, &b, 1); }
static void put16(Out *o, int v) { put8(o, v >> 8), put8(o, v); }
static void put32(Out *o, uint32_t v) { put16(o, v >> 16), put16(o, v & 0xffff); }
static void put32_little(Out *o, uint32_t v) { put(o, (uint8_t[]){v, v >> 8, v >> 16, v >> 24}, 4); }
static uint32_t big32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t little32(const uint8_t *p) { return (uint32_t)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]; }
static int clamp(int v, int least, int most) { return v < least ? least : v > most ? most : v; }

// What an image has beside its pixels
typedef struct {
  int orientation;   // of Exif: 1 is upright
  Out profile;       // ICC: what its colours are. None for sRGB, which needs none.
  Out chunks;        // PNG: others about its colours, as they were
} Extra;

// The common case by far is a profile that says sRGB, in 500 bytes or more
static int is_srgb(const uint8_t *p, size_t n) {
  size_t most = n < 4096 ? n : 4096;
  for (size_t i = 0; i + 8 <= most; i++) {
    if (!memcmp(p + i, "sRGB", 4) || !memcmp(p + i, "s\0R\0G\0B", 7)) return 1;
  }
  return 0;
}

// ---- JPEG: reading what stb_image leaves out

static int exif_orientation(const uint8_t *p, size_t n) {
  if (n < 14 || memcmp(p, "Exif\0\0", 6)) return 1;
  p += 6, n -= 6;
  int little = p[0] == 'I';
#define GET16(at) (little ? p[at] | p[(at) + 1] << 8 : p[at] << 8 | p[(at) + 1])
  size_t at = little ? little32(p + 4) : big32(p + 4);
  if (at > n || n - at < 2) return 1;
  int count = GET16(at);
  for (at += 2; count-- > 0 && n - at >= 12; at += 12) {
    if (GET16(at) != 0x112) continue;
    int value = GET16(at + 8);
    return value >= 1 && value <= 8 ? value : 1;
  }
#undef GET16
  return 1;
}

// Returns how many colours a pixel has, 0 when this is no good JPEG. `bare` is
// the file without comments, previews, places and the like.
static int read_jpeg(const uint8_t *p, size_t n, Extra *extra, Out *bare) {
  int colours = 0;
  size_t at = 2;
  put(bare, p, 2);
  while (at + 4 <= n) {
    if (p[at] != 0xff) return 0;
    int marker = p[at + 1];
    if (marker == 0xff) { at++; continue; }
    size_t size = p[at + 2] << 8 | p[at + 3];
    if (size < 2 || n - at - 2 < size) return 0;
    const uint8_t *data = p + at + 4;
    size_t length = size - 2;
    int keep = 1;
    if (marker == 0xe1) {
      if (extra->orientation == 1) extra->orientation = exif_orientation(data, length);
      keep = 0;
    } else if (marker == 0xe2 && length > 14 && !memcmp(data, "ICC_PROFILE", 12)) {
      put(&extra->profile, data + 14, length - 14); // in parts, which are in order
      keep = 0;
    } else if ((marker >= 0xe2 && marker <= 0xed) || marker == 0xef || marker == 0xfe) {
      keep = 0;
    } else if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc) {
      if (length < 6) return 0;
      colours = data[5];
    } else if (marker == 0xda) {
      if (extra->profile.n && is_srgb(extra->profile.p, extra->profile.n)) extra->profile.n = 0;
      for (size_t i = 0, parts = (extra->profile.n + 65518) / 65519; i < parts; i++) {
        size_t part = i + 1 < parts ? 65519 : extra->profile.n - i * 65519;
        put16(bare, 0xffe2), put16(bare, part + 16), put(bare, "ICC_PROFILE", 12), put8(bare, i + 1), put8(bare, parts);
        put(bare, extra->profile.p + i * 65519, part);
      }
      put(bare, p + at, n - at);
      return colours;
    }
    if (keep) put(bare, p + at, size + 2);
    at += size + 2;
  }
  return 0;
}

// Upright, whatever way the camera was held
static uint8_t *turned(uint8_t *pixels, int *width, int *height, int channels, int orientation) {
  if (orientation == 1) return pixels;
  int w = *width, h = *height, swap = orientation >= 5;
  uint8_t *out = malloc((size_t)w * h * channels);
  if (out) {
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        int a = x, b = y; // where it goes
        switch (orientation) {
          case 2: a = w - 1 - x; break;
          case 3: a = w - 1 - x, b = h - 1 - y; break;
          case 4: b = h - 1 - y; break;
          case 5: a = y, b = x; break;
          case 6: a = h - 1 - y, b = x; break;
          case 7: a = h - 1 - y, b = w - 1 - x; break;
          case 8: a = y, b = w - 1 - x; break;
        }
        memcpy(out + ((size_t)b * (swap ? h : w) + a) * channels, pixels + ((size_t)y * w + x) * channels, channels);
      }
    }
    if (swap) *width = h, *height = w;
  }
  free(pixels);
  return out;
}

// ---- JPEG: writing. Progressive, with codes made for the image, and with the
// numbers chosen that cost least for what they lose ("trellis").

static const uint8_t ZIGZAG[64] = {
  0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
  35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// How much each frequency may lose at quality 50: N. Robidoux's table, which
// mozjpeg uses for brightness and colour
static const uint16_t STEPS[64] = {
  16, 16, 16, 18,  25,  37,  56,  85,  16, 17, 20,  27,  34,  40,  53,  75,  16, 20, 24,  31,  43,  62,  91,  135,
  18, 27, 31, 40,  53,  74,  106, 156, 25, 34, 43,  53,  69,  94,  131, 189, 37, 40, 62,  74,  94,  124, 169, 238,
  56, 53, 91, 106, 131, 169, 226, 311, 85, 75, 135, 156, 189, 238, 311, 418};

typedef struct { uint32_t counts[257]; uint16_t code[256]; uint8_t size[256], lengths[17], values[256]; int used; } Codes;
typedef struct { Out *out; uint64_t bits; int count; } Writer;

static void put_bits(Writer *w, uint32_t value, int size) {
  w->bits = w->bits << size | (value & ((1u << size) - 1));
  for (w->count += size; w->count >= 8;) {
    int byte = w->bits >> (w->count -= 8) & 255;
    put8(w->out, byte);
    if (byte == 255) put8(w->out, 0);
  }
}
static void finish(Writer *w) { if (w->count) put_bits(w, 127, 8 - w->count); }

// The shortest codes of at most 16 bits: as in the JPEG standard, K.2
static void make_codes(Codes *c) {
  int size[257] = {0}, other[257], per_length[64] = {0};
  uint32_t counts[257];
  memcpy(counts, c->counts, sizeof(counts));
  counts[256] = 1; // so that no code is all ones
  for (int i = 0; i < 257; i++) other[i] = -1;
  for (;;) {
    int a = -1, b = -1;
    for (int i = 0; i < 257; i++) if (counts[i] && (a < 0 || counts[i] <= counts[a])) a = i;
    for (int i = 0; i < 257; i++) if (counts[i] && i != a && (b < 0 || counts[i] <= counts[b])) b = i;
    if (b < 0) break;
    counts[a] += counts[b], counts[b] = 0;
    for (size[a]++; other[a] >= 0; size[a]++) a = other[a];
    other[a] = b;
    for (size[b]++; other[b] >= 0; size[b]++) b = other[b];
  }
  for (int i = 0; i < 257; i++) if (size[i]) per_length[clamp(size[i], 1, 63)]++;
  for (int i = 63; i > 16; i--) {
    while (per_length[i] > 0) {
      int j = i - 2;
      while (!per_length[j]) j--;
      per_length[i] -= 2, per_length[i - 1]++, per_length[j + 1] += 2, per_length[j]--;
    }
  }
  int last = 16;
  while (last && !per_length[last]) last--;
  if (last) per_length[last]--;
  c->used = 0;
  for (int length = 1; length < 64; length++) {
    for (int i = 0; i < 256; i++) if (size[i] == length) c->values[c->used++] = i;
  }
  memset(c->size, 0, sizeof(c->size));
  int code = 0, k = 0;
  for (int length = 1; length <= 16; length++, code <<= 1) {
    c->lengths[length] = per_length[length];
    for (int i = 0; i < per_length[length]; i++, k++) c->code[c->values[k]] = code++, c->size[c->values[k]] = length;
  }
}
static void put_codes(Out *o, const Codes *c, int id) {
  put16(o, 0xffc4), put16(o, 19 + c->used), put8(o, id), put(o, c->lengths + 1, 16), put(o, c->values, c->used);
}

static int bits_of(int v) { return v ? 32 - __builtin_clz(v < 0 ? -v : v) : 0; }

// A colour of the image, in blocks of 8 by 8
typedef struct {
  int across, down;       // blocks, with those that fill up the last squares
  int real_across, real_down;
  int sampling;
  float *wanted;          // 64 a block, in zigzag order, in steps
  int16_t *blocks;
} Plane;

// Eight numbers at once. The compiler makes of it what the processor has.
typedef float Eight __attribute__((vector_size(32)));
typedef int32_t EightInts __attribute__((vector_size(32)));
typedef uint8_t EightBytes __attribute__((vector_size(8)));
typedef uint8_t Bytes32 __attribute__((vector_size(32)));
#define ALWAYS_INLINE static inline __attribute__((always_inline))

// Arai, Agui and Nakajima's transform of eight columns. It leaves its results
// scaled, by SCALE.
ALWAYS_INLINE void transform(Eight *d) {
  Eight a0 = d[0] + d[7], a7 = d[0] - d[7], a1 = d[1] + d[6], a6 = d[1] - d[6];
  Eight a2 = d[2] + d[5], a5 = d[2] - d[5], a3 = d[3] + d[4], a4 = d[3] - d[4];
  Eight b0 = a0 + a3, b3 = a0 - a3, b1 = a1 + a2, b2 = a1 - a2;
  d[0] = b0 + b1, d[4] = b0 - b1;
  Eight z = (b2 + b3) * 0.707106781f;
  d[2] = b3 + z, d[6] = b3 - z;
  b0 = a4 + a5, b1 = a5 + a6, b2 = a6 + a7;
  Eight z5 = (b0 - b2) * 0.382683433f, z2 = 0.541196100f * b0 + z5, z4 = 1.306562965f * b2 + z5, z3 = b1 * 0.707106781f;
  Eight c0 = a7 + z3, c1 = a7 - z3;
  d[5] = c1 + z2, d[3] = c1 - z2, d[1] = c0 + z4, d[7] = c0 - z4;
}
ALWAYS_INLINE void swap_sides(Eight *d) { // rows become columns
  Eight a[8], b[8];
  for (int i = 0; i < 4; i++) {
    a[2 * i] = __builtin_shufflevector(d[i], d[i + 4], 0, 8, 1, 9, 2, 10, 3, 11);
    a[2 * i + 1] = __builtin_shufflevector(d[i], d[i + 4], 4, 12, 5, 13, 6, 14, 7, 15);
  }
  for (int i = 0; i < 4; i++) {
    b[2 * i] = __builtin_shufflevector(a[i], a[i + 4], 0, 8, 1, 9, 2, 10, 3, 11);
    b[2 * i + 1] = __builtin_shufflevector(a[i], a[i + 4], 4, 12, 5, 13, 6, 14, 7, 15);
  }
  for (int i = 0; i < 4; i++) {
    d[2 * i] = __builtin_shufflevector(b[i], b[i + 4], 0, 8, 1, 9, 2, 10, 3, 11);
    d[2 * i + 1] = __builtin_shufflevector(b[i], b[i + 4], 4, 12, 5, 13, 6, 14, 7, 15);
  }
}
static const float SCALE[8] = {1, 1.387039845f, 1.306562965f, 1.175875602f, 1, 0.785694958f, 0.541196100f, 0.275899379f};

// The blocks of plane `c`, ready for choose()
ALWAYS_INLINE void blocks_of(Plane *p, const uint8_t *pixels, int width, int height, int channels, int c, int shrink, const uint16_t *steps) {
  static const float TO[3][4] = {{0.299f, 0.587f, 0.114f, -128}, {-0.168736f, -0.331264f, 0.5f, 0}, {0.5f, -0.418688f, -0.081312f, 0}};
  const float *to = TO[c], share = shrink == 2 ? 0.25f : 1;
  float factors[64];
  for (int i = 0; i < 64; i++) factors[i] = 1 / (SCALE[i / 8] * SCALE[i % 8] * 8 * steps[i]);
  for (size_t b = 0; b < (size_t)p->across * p->down; b++) {
    int left = (int)(b % p->across) * 8 * shrink, top = (int)(b / p->across) * 8 * shrink, side = 8 * shrink;
    // Past the edges the last pixel goes on
    uint8_t copy[16 * 16 * 3];
    const uint8_t *from = pixels + ((size_t)top * width + left) * channels;
    size_t stride = (size_t)width * channels;
    if (left + side > width || top + side > height) {
      for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
          int at_x = left + x < width ? left + x : width - 1, at_y = top + y < height ? top + y : height - 1;
          memcpy(copy + (y * side + x) * channels, pixels + ((size_t)at_y * width + at_x) * channels, channels);
        }
      }
      from = copy, stride = side * channels;
    }
    Eight d[8];
    for (int y = 0; y < 8; y++) {
      const uint8_t *q = from + y * shrink * stride;
      EightInts v[3] = {{0}};
      if (channels == 1) {
        EightBytes grey;
        memcpy(&grey, q, 8);
        v[0] = __builtin_convertvector(grey, EightInts);
      } else if (shrink == 1) {
        Bytes32 row = {0};
        memcpy(&row, q, 24);
#define EVERY_3RD(k) __builtin_convertvector(__builtin_shufflevector(row, row, k, k + 3, k + 6, k + 9, k + 12, k + 15, k + 18, k + 21), EightInts)
        v[0] = EVERY_3RD(0), v[1] = EVERY_3RD(1), v[2] = EVERY_3RD(2);
      } else {
        for (int i = 0; i < 2; i++) {
          Bytes32 row = {0}, more = {0};
          memcpy(&row, q + i * stride, 24), memcpy(&more, q + i * stride + 24, 24);
#define EVERY_6TH(k) __builtin_convertvector(__builtin_shufflevector(row, more, k, k + 6, k + 12, k + 18, k + 32, k + 38, k + 44, k + 50), EightInts)
          v[0] += EVERY_6TH(0) + EVERY_6TH(3), v[1] += EVERY_6TH(1) + EVERY_6TH(4), v[2] += EVERY_6TH(2) + EVERY_6TH(5);
        }
      }
      d[y] = __builtin_convertvector(v[0], Eight);
      if (channels == 1) d[y] -= 128;
      else d[y] = (d[y] * to[0] + __builtin_convertvector(v[1], Eight) * to[1] + __builtin_convertvector(v[2], Eight) * to[2]) * share + to[3];
    }
    transform(d), swap_sides(d), transform(d), swap_sides(d);
    int32_t whole[64];
    for (int i = 0; i < 8; i++) {
      Eight factor;
      memcpy(&factor, factors + 8 * i, sizeof(factor));
      d[i] *= factor;
      Eight near = d[i] + 12582912.0f; // its last bits are then the whole number
      memcpy(whole + 8 * i, &near, sizeof(near));
    }
    const float *scaled = (const float *)d;
    for (int k = 0; k < 64; k++) {
      p->wanted[b * 64 + k] = scaled[ZIGZAG[k]];
      p->blocks[b * 64 + k] = clamp(whole[ZIGZAG[k]] - 0x4b400000, k ? -1023 : -1024, 1023);
    }
  }
}
#ifdef __x86_64__ // the same, with what not each processor has
__attribute__((target("avx2"))) static void blocks_avx2(Plane *p, const uint8_t *pixels, int width, int height, int channels, int c, int shrink, const uint16_t *steps) {
  blocks_of(p, pixels, width, height, channels, c, shrink, steps);
}
#endif
static void make_blocks(Plane *p, const uint8_t *pixels, int width, int height, int channels, int c, int shrink, const uint16_t *steps) {
#ifdef __x86_64__
  __builtin_cpu_init();
  if (__builtin_cpu_supports("avx2") && !getenv("NO_ASSEMBLY")) { blocks_avx2(p, pixels, width, height, channels, c, shrink, steps); return; }
#endif
  blocks_of(p, pixels, width, height, channels, c, shrink, steps);
}

// One scan: part of the frequencies of a plane. Without a writer it counts.
static void scan_rest(const Plane *plane, int first, int last, Codes *codes, Writer *w) {
  int ends = 0; // blocks in a row with nothing more
#define SYMBOL(s) do { if (w) put_bits(w, codes->code[s], codes->size[s]); else codes->counts[s]++; } while (0)
#define FLUSH_ENDS() do { if (ends) { \
    int size = bits_of(ends) - 1; \
    SYMBOL(size << 4); \
    if (w && size) put_bits(w, ends, size); \
    ends = 0; \
  } } while (0)
  for (int y = 0; y < plane->real_down; y++) {
    const int16_t *block = plane->blocks + (size_t)y * plane->across * 64;
    for (int x = 0; x < plane->real_across; x++, block += 64) {
      int run = 0;
      for (int k = first; k <= last; k++) {
        int v = block[k];
        if (!v) { run++; continue; }
        FLUSH_ENDS();
        for (; run > 15; run -= 16) SYMBOL(0xf0);
        int size = bits_of(v);
        SYMBOL(run << 4 | size);
        if (w) put_bits(w, v < 0 ? v - 1 : v, size);
        run = 0;
      }
      if (run && ++ends == 0x7fff) FLUSH_ENDS();
    }
  }
  FLUSH_ENDS();
#undef FLUSH_ENDS
#undef SYMBOL
}

static void scan_start(const Plane *planes, int count, int wide, int high, Codes *codes, Writer *w) {
  int before[3] = {0};
  for (int y = 0; y < high; y++) {
    for (int x = 0; x < wide; x++) {
      for (int c = 0; c < count; c++) {
        const Plane *p = &planes[c];
        int s = count == 1 ? 1 : p->sampling;
        Codes *code = &codes[c > 0];
        for (int i = 0; i < s * s; i++) {
          int v = p->blocks[((size_t)(y * s + i / s) * p->across + x * s + i % s) * 64];
          int change = v - before[c], size = bits_of(change);
          before[c] = v;
          if (!w) { code->counts[size]++; continue; }
          put_bits(w, code->code[size], code->size[size]);
          if (size) put_bits(w, change < 0 ? change - 1 : change, size);
        }
      }
    }
  }
}

// For each block the numbers that lose little and take few bits: the cheapest
// path through its frequencies. `lambda` is what a bit may cost in loss.
static void choose(Plane *plane, const Codes *codes, float lambda) {
  for (size_t b = 0; b < (size_t)plane->across * plane->down; b++) {
    const float *wanted = plane->wanted + b * 64;
    int16_t *block = plane->blocks + b * 64;
    float lost[64], best[64], energy = 0; // lost: when all up to here are 0
    int from[64], value[64], places[64], count = 1;
    lost[0] = best[0] = 0, places[0] = 0;
    for (int k = 1; k < 64; k++) energy += wanted[k] * wanted[k], lost[k] = energy;
    float end_cost = lambda * codes->size[0] * 0.5f; // shared with the blocks next to it
    for (int k = 1; k < 64; k++) {
      float size = fabsf(wanted[k]);
      int most = (int)(size + 0.5f);
      if (!most) continue;
      most = most > 1023 ? 1023 : most;
      float least = INFINITY;
      for (int v = most; v && v >= most - 1; v--) {
        int bits = bits_of(v);
        float loss = (size - v) * (size - v) + lost[k - 1];
        for (int i = count - 1; i >= 0; i--) {
          int j = places[i], run = k - j - 1;
          int length = codes->size[(run & 15) << 4 | bits];
          float cost = best[j] - lost[j] + loss + lambda * ((run >> 4) * (codes->size[0xf0] ? codes->size[0xf0] : 12) + (length ? length : 16) + bits);
          if (cost < least) least = cost, from[k] = j, value[k] = v;
        }
      }
      best[k] = least;
      places[count++] = k;
    }
    float least = INFINITY;
    int last = 0;
    for (int i = 0; i < count; i++) {
      int k = places[i];
      float cost = best[k] + lost[63] - lost[k] + (k < 63 ? end_cost : 0);
      if (cost < least) least = cost, last = k;
    }
    memset(block + 1, 0, 63 * sizeof(*block));
    for (int k = last; k; k = from[k]) block[k] = wanted[k] < 0 ? -value[k] : value[k];
  }
}

// `pixels` has 1 or 3 colours a pixel
#ifndef LAMBDA
#define LAMBDA 0.08f
#endif
static Bytes write_jpeg(const uint8_t *pixels, int width, int height, int channels, int quality, const Out *profile) {
  Out out = {0};
  Plane planes[3] = {{0}};
  uint16_t steps[64];
  int scale = quality < 50 ? 5000 / quality : 200 - 2 * quality;
  for (int i = 0; i < 64; i++) steps[i] = clamp((STEPS[i] * scale + 50) / 100, 1, 255);
  int square = channels == 3 ? 16 : 8, wide = (width + square - 1) / square, high = (height + square - 1) / square;
  Codes *codes = calloc(2, sizeof(Codes));
  int ok = codes != NULL;
  for (int c = 0; c < channels && ok; c++) {
    Plane *p = &planes[c];
    p->sampling = channels == 3 && !c ? 2 : 1;
    p->across = wide * p->sampling, p->down = high * p->sampling;
    int shrink = channels == 3 && c ? 2 : 1;
    p->real_across = ((width + shrink - 1) / shrink + 7) / 8, p->real_down = ((height + shrink - 1) / shrink + 7) / 8;
    size_t blocks = (size_t)p->across * p->down;
    p->wanted = malloc(blocks * 64 * sizeof(float));
    p->blocks = malloc(blocks * 64 * sizeof(int16_t));
    if (!p->wanted || !p->blocks) { ok = 0; break; }
    make_blocks(p, pixels, width, height, channels, c, shrink, steps);
    // Codes as they would be without the choice, to know what things cost
    memset(codes, 0, sizeof(*codes));
    scan_rest(p, 1, 63, codes, NULL);
    make_codes(codes);
    choose(p, codes, LAMBDA);
  }
  if (ok) {
    put(&out, "\xff\xd8\xff\xe0\0\x10JFIF\0\1\1\0\0\1\0\1\0\0", 20);
    for (size_t i = 0, parts = (profile->n + 65518) / 65519; i < parts; i++) {
      size_t part = i + 1 < parts ? 65519 : profile->n - i * 65519;
      put16(&out, 0xffe2), put16(&out, part + 16), put(&out, "ICC_PROFILE", 12), put8(&out, i + 1), put8(&out, parts);
      put(&out, profile->p + i * 65519, part);
    }
    put16(&out, 0xffdb), put16(&out, 67), put8(&out, 0);
    for (int k = 0; k < 64; k++) put8(&out, steps[ZIGZAG[k]]);
    put16(&out, 0xffc2), put16(&out, 8 + 3 * channels), put8(&out, 8), put16(&out, height), put16(&out, width), put8(&out, channels);
    for (int c = 0; c < channels; c++) put8(&out, c + 1), put8(&out, planes[c].sampling * 17), put8(&out, 0);

    Writer w = {&out, 0, 0};
    memset(codes, 0, 2 * sizeof(*codes));
    scan_start(planes, channels, channels == 1 ? planes->real_across : wide, channels == 1 ? planes->real_down : high, codes, NULL);
    for (int i = 0; i < (channels == 3 ? 2 : 1); i++) make_codes(&codes[i]), put_codes(&out, &codes[i], i);
    put16(&out, 0xffda), put16(&out, 6 + 2 * channels), put8(&out, channels);
    for (int c = 0; c < channels; c++) put8(&out, c + 1), put8(&out, c ? 0x10 : 0);
    put8(&out, 0), put8(&out, 0), put8(&out, 0);
    scan_start(planes, channels, channels == 1 ? planes->real_across : wide, channels == 1 ? planes->real_down : high, codes, &w);
    finish(&w);
    static const uint8_t SCANS[4][3] = {{0, 1, 8}, {1, 1, 63}, {2, 1, 63}, {0, 9, 63}}; // plane, first, last
    for (int s = 0; s < 4; s++) {
      if (SCANS[s][0] >= channels) continue;
      const Plane *p = &planes[SCANS[s][0]];
      w = (Writer){&out, 0, 0};
      memset(codes, 0, sizeof(*codes));
      scan_rest(p, SCANS[s][1], SCANS[s][2], codes, NULL);
      make_codes(codes), put_codes(&out, codes, 0x10);
      put16(&out, 0xffda), put16(&out, 8), put8(&out, 1), put8(&out, SCANS[s][0] + 1), put8(&out, 0);
      put8(&out, SCANS[s][1]), put8(&out, SCANS[s][2]), put8(&out, 0);
      scan_rest(p, SCANS[s][1], SCANS[s][2], codes, &w);
      finish(&w);
    }
    put16(&out, 0xffd9);
  }
  for (int c = 0; c < 3; c++) free(planes[c].wanted), free(planes[c].blocks);
  free(codes);
  if (!ok || out.failed) { free(out.p); return (Bytes){0}; }
  return (Bytes){out.p, out.n};
}

// ---- PNG

static const char PNG_START[] = "\x89PNG\r\n\x1a\n";

// 0: to leave as it is
static int read_png(const uint8_t *p, size_t n, Extra *extra) {
  for (size_t at = 8; at + 12 <= n;) {
    size_t size = big32(p + at);
    const uint8_t *kind = p + at + 4;
    if (size > n - at - 12) return 0;
    if (!memcmp(kind, "acTL", 4)) return 0; // it moves
    if (!memcmp(kind, "IDAT", 4)) return 1;
    if (!memcmp(kind, "iCCP", 4)) {
      const uint8_t *data = kind + 4, *end = memchr(data, 0, size < 80 ? size : 80);
      struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
      size_t room = 1 << 22, length = 0;
      uint8_t *profile = malloc(room);
      if (d && profile && end && end + 2 < data + size &&
          !libdeflate_zlib_decompress(d, end + 2, data + size - end - 2, profile, room, &length) && !is_srgb(profile, length)) {
        put(&extra->profile, profile, length);
        put(&extra->chunks, p + at, size + 12);
      }
      free(profile);
      libdeflate_free_decompressor(d);
    } else if (!memcmp(kind, "gAMA", 4) || !memcmp(kind, "cHRM", 4) || !memcmp(kind, "sRGB", 4)) {
      put(&extra->chunks, p + at, size + 12);
    }
    at += size + 12;
  }
  return 0;
}

static void put_chunk(Out *o, const char *kind, const uint8_t *data, size_t n) {
  put32(o, n);
  size_t start = o->n;
  put(o, kind, 4), put(o, data, n);
  if (!o->failed) put32(o, libdeflate_crc32(0, o->p + start, n + 4));
}

static size_t packed(const uint8_t *data, size_t n, int level, uint8_t **out) {
  struct libdeflate_compressor *c = libdeflate_alloc_compressor(level);
  if (!c) return 0;
  size_t room = libdeflate_zlib_compress_bound(c, n);
  size_t size = (*out = malloc(room)) ? libdeflate_zlib_compress(c, data, n, *out, room) : 0;
  libdeflate_free_compressor(c);
  return size;
}

// Each row less what the row above and the pixel before foretell: the way that
// leaves the smallest numbers, which pack best
static void filter(const uint8_t *rows, size_t stride, int height, int bytes, uint8_t *out) {
  uint8_t *tries = malloc(5 * stride), *nothing = calloc(1, stride);
  for (int y = 0; tries && nothing && y < height; y++) {
    const uint8_t *row = rows + y * stride, *up = y ? row - stride : nothing;
    uint32_t sums[5] = {0};
    int best = 0;
    for (size_t i = 0; i < stride; i++) {
      int a = i >= (size_t)bytes ? row[i - bytes] : 0, b = up[i], c = i >= (size_t)bytes ? up[i - bytes] : 0;
      int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
      uint8_t v[5] = {row[i], row[i] - a, row[i] - b, row[i] - (a + b) / 2, row[i] - (pa <= pb && pa <= pc ? a : pb <= pc ? b : c)};
      for (int f = 0; f < 5; f++) tries[f * stride + i] = v[f], sums[f] += abs((int8_t)v[f]);
    }
    for (int f = 1; f < 5; f++) if (sums[f] < sums[best]) best = f;
    out[y * (stride + 1)] = best;
    memcpy(out + y * (stride + 1) + 1, tries + best * stride, stride);
  }
  free(tries), free(nothing);
}

typedef struct { uint8_t c[4]; } Colour;
typedef struct { Colour list[256]; int count; } Palette;

// Rows of `bits` per value. `palette` is NULL for plain colours. Gives up when
// it is plain that it takes more than `most` bytes (0: any will do).
static Bytes write_png(const uint8_t *rows, int width, int height, int channels, int bits, const Palette *palette, const Extra *extra, size_t most) {
  size_t stride = ((size_t)width * channels * bits + 7) / 8, size = (stride + 1) * height;
  uint8_t *plain = calloc(1, size), *ways[2] = {0};
  size_t sizes[2] = {0};
  Out out = {0};
  if (plain) {
    for (int y = 0; y < height; y++) memcpy(plain + y * (stride + 1) + 1, rows + y * stride, stride);
    int is_large = size >= 20000000, has_choice = bits == 8 && !palette;
    if (is_large || has_choice) sizes[0] = packed(plain, size, 9, &ways[0]);
    if (has_choice) {
      filter(rows, stride, height, channels, plain);
      sizes[1] = packed(plain, size, 9, &ways[1]);
    }
    int way = sizes[1] && (!sizes[0] || sizes[1] < sizes[0]);
    uint8_t *small = NULL;
    // The slow packing below saves some 5%
    if (most && sizes[way] * 0.85 > most) { free(ways[0]), free(ways[1]), free(plain); return (Bytes){0}; }
    if (way == 0) for (int y = 0; y < height; y++) plain[y * (stride + 1)] = 0, memcpy(plain + y * (stride + 1) + 1, rows + y * stride, stride);
    size_t least = is_large ? 0 : packed(plain, size, 12, &small);
    if (sizes[way] && (!least || least > sizes[way])) free(small), small = ways[way], least = sizes[way], ways[way] = NULL;
    uint8_t head[13] = {width >> 24, width >> 16, width >> 8, width, height >> 24, height >> 16, height >> 8, height,
                        bits, palette ? 3 : (const uint8_t[]){0, 0, 4, 2, 6}[channels]};
    put(&out, PNG_START, 8);
    put_chunk(&out, "IHDR", head, 13);
    put(&out, extra->chunks.p, extra->chunks.n);
    if (palette) {
      uint8_t colours[768], alphas[256];
      int see_through = 0;
      for (int i = 0; i < palette->count; i++) {
        memcpy(colours + 3 * i, palette->list[i].c, 3);
        alphas[i] = palette->list[i].c[3];
        if (alphas[i] < 255) see_through = i + 1;
      }
      put_chunk(&out, "PLTE", colours, 3 * palette->count);
      if (see_through) put_chunk(&out, "tRNS", alphas, see_through);
    }
    put_chunk(&out, "IDAT", small, least);
    put_chunk(&out, "IEND", NULL, 0);
    if (!least) out.failed = 1;
    free(small);
  }
  free(plain), free(ways[0]), free(ways[1]);
  if (!out.n || out.failed) { free(out.p); return (Bytes){0}; }
  return (Bytes){out.p, out.n};
}

// Colours of the image, each with how often it is there
typedef struct { Colour colour; uint32_t count; int next, use; } Seen;
typedef struct { Seen *list; int count, room; int *heads; int exact; } Colours;
#define HEADS 65536

static uint32_t as_number(Colour c) { uint32_t v; memcpy(&v, c.c, 4); return v; }
static int place_of(const Colours *s, Colour c) {
  int i = s->heads[(as_number(c) * 2654435761u) >> 16];
  while (i >= 0 && as_number(s->list[i].colour) != as_number(c)) i = s->list[i].next;
  return i;
}
// With more than `most`, less exact: the lowest bits are left out; or, `only_exact`, none
static int count_colours(Colours *s, const Colour *pixels, size_t n, int most, int only_exact) {
  if (!s->heads) s->heads = malloc(HEADS * sizeof(int));
  for (int drop = 0; s->heads && drop < (only_exact ? 1 : 5); drop++) {
    memset(s->heads, 255, HEADS * sizeof(int));
    s->count = 0;
    uint8_t mask = 255 << drop;
    size_t i = 0;
    for (; i < n; i++) {
      Colour c = pixels[i];
      for (int k = 0; k < 4; k++) c.c[k] = (c.c[k] & mask) | (drop ? c.c[k] >> (8 - drop) : 0);
      int at = place_of(s, c);
      if (at < 0) {
        if (s->count == most) break;
        if (s->count == s->room) {
          Seen *more = realloc(s->list, (s->room = s->room * 2 + 1024) * sizeof(Seen));
          if (!more) return 0;
          s->list = more;
        }
        at = s->count++;
        uint32_t head = (as_number(c) * 2654435761u) >> 16;
        s->list[at] = (Seen){c, 0, s->heads[head], 0};
        s->heads[head] = at;
      }
      s->list[at].count++;
    }
    s->exact = !drop;
    if (i == n) return 1;
  }
  return 0;
}

// A palette of at most 256 colours near those of the image: boxes of colours
// are cut in two where they differ most, and then the colours move to the middle
// of what uses them. Returns the mean loss of a channel, squared.
typedef struct { float sum[4], square[4], count; int first, last; } Box;

static void measure(Box *box, const Seen *list, const int *order) {
  memset(box->sum, 0, sizeof(box->sum)), memset(box->square, 0, sizeof(box->square)), box->count = 0;
  for (int i = box->first; i < box->last; i++) {
    const Seen *s = &list[order[i]];
    float n = s->count;
    box->count += n;
    for (int k = 0; k < 4; k++) box->sum[k] += n * s->colour.c[k], box->square[k] += n * s->colour.c[k] * s->colour.c[k];
  }
}
static float spread(const Box *box, int *channel) {
  float most = -1;
  for (int k = 0; k < 4; k++) {
    float v = box->square[k] - box->sum[k] * box->sum[k] / box->count;
    if (v > most) most = v, *channel = k;
  }
  return box->last - box->first > 1 ? most : -1;
}

static float distance(const float *a, const float *b) {
  float d = 0;
  for (int k = 0; k < 4; k++) d += (a[k] - b[k]) * (a[k] - b[k]);
  return d;
}
// The first of the nearest. In assembly, and this processor can run it: that,
// with the same result to the last bit.
typedef int Nearest(const float (*centres)[256], int count, const float *c, float *loss);
Nearest nearest_c, nearest_avx2, nearest_avx512, nearest_neon;
int nearest_c(const float (*centres)[256], int count, const float *c, float *loss) {
  float d[256] = {0};
  for (int i = 0; i < count; i++) {
    float r = centres[0][i] - c[0], g = centres[1][i] - c[1], b = centres[2][i] - c[2], a = centres[3][i] - c[3];
    d[i] = r * r + g * g + b * b + a * a;
  }
  int best = 0;
  for (int i = 1; i < count; i++) if (d[i] < d[best]) best = i;
  *loss = d[best];
  return best;
}
static Nearest *best_nearest(void) {
  if (getenv("NO_ASSEMBLY")) return nearest_c;
#if defined(__x86_64__)
  __builtin_cpu_init();
  return __builtin_cpu_supports("avx512f") ? nearest_avx512 : __builtin_cpu_supports("avx2") ? nearest_avx2 : nearest_c;
#elif defined(__aarch64__)
  return nearest_neon;
#else
  return nearest_c;
#endif
}
static void fill_up(float centres[4][256], int count) { // the assembly takes 16 at a time
  for (int i = count; i % 16; i++) for (int k = 0; k < 4; k++) centres[k][i] = INFINITY;
}

static float make_palette(Colours *s, Palette *palette, float centres[4][256], int most_colours) {
  int *order = malloc(s->count * sizeof(int)), *other = malloc(s->count * sizeof(int)), count = 1;
  Box boxes[256] = {{{0}, {0}, 0, 0, s->count}};
  if (!order || !other) { free(order), free(other); return INFINITY; }
  for (int i = 0; i < s->count; i++) order[i] = i;
  measure(&boxes[0], s->list, order);
  while (count < most_colours) {
    int widest = -1, channel = 0;
    float most = 0;
    for (int i = 0; i < count; i++) {
      int k = 0;
      float v = spread(&boxes[i], &k);
      if (v > most) most = v, widest = i, channel = k;
    }
    if (widest < 0) break;
    Box *box = &boxes[widest], *new = &boxes[count];
    float middle = box->sum[channel] / box->count;
    int low = box->first, high = 0;
    for (int i = box->first; i < box->last; i++) {
      if (s->list[order[i]].colour.c[channel] <= middle) order[low++] = order[i];
      else other[high++] = order[i];
    }
    memcpy(order + low, other, high * sizeof(int));
    if (low == box->first || low == box->last) break;
    *new = (Box){{0}, {0}, 0, low, box->last};
    box->last = low;
    measure(box, s->list, order), measure(new, s->list, order);
    count++;
  }
  for (int i = 0; i < count; i++) for (int k = 0; k < 4; k++) centres[k][i] = boxes[i].sum[k] / boxes[i].count;
  fill_up(centres, count);
  free(order), free(other);

  Nearest *nearest = best_nearest();
  double lost = 0, pixels = 0;
  for (int round = 0; round < 5; round++) {
    static _Thread_local double sums[256][5];
    memset(sums, 0, sizeof(sums));
    lost = pixels = 0;
    for (int i = 0; i < s->count; i++) {
      float c[4], loss;
      for (int k = 0; k < 4; k++) c[k] = s->list[i].colour.c[k];
      int at = nearest((const float (*)[256])centres, count, c, &loss);
      double n = s->list[i].count;
      lost += n * loss, pixels += n;
      for (int k = 0; k < 4; k++) sums[at][k] += n * c[k];
      sums[at][4] += n;
    }
    if (round == 4) break;
    for (int i = 0; i < count; i++) if (sums[i][4]) for (int k = 0; k < 4; k++) centres[k][i] = lrint(sums[i][k] / sums[i][4]);
  }
  palette->count = count;
  return lost / pixels / 3;
}

static int by_clearness(const void *a, const void *b) { // those with an alpha come first: tRNS is then short
  const Colour *x = a, *y = b;
  if ((x->c[3] == 255) != (y->c[3] == 255)) return (x->c[3] == 255) - (y->c[3] == 255);
  int p = x->c[0] * 3 + x->c[1] * 6 + x->c[2], q = y->c[0] * 3 + y->c[1] * 6 + y->c[2];
  return p != q ? p - q : memcmp(x, y, 4);
}

static Bytes with_palette(const uint8_t *pixels, int width, int height, Colours *colours, const Extra *extra, int exact) {
  Palette palette = {0};
  float (*centres)[256] = calloc(4, sizeof(*centres));
  uint8_t *index = malloc((size_t)width * height);
  Bytes result = {0};
  if (!centres || !index) goto end;
  if (exact) {
    palette.count = colours->count;
    for (int i = 0; i < colours->count; i++) palette.list[i] = colours->list[i].colour;
  } else {
    int least = 0; // as few colours as will do
    for (int n = 256; n >= 8 && make_palette(colours, &palette, centres, n) <= (n == 256 ? MOST_LOST : MOST_LOST_MORE); n /= 2) least = n;
    if (!least) goto end;
    make_palette(colours, &palette, centres, least);
    for (int i = 0; i < palette.count; i++) for (int k = 0; k < 4; k++) palette.list[i].c[k] = clamp(lrintf(centres[k][i]), 0, 255);
  }
  qsort(palette.list, palette.count, sizeof(Colour), by_clearness);
  if (exact) {
    for (int i = 0; i < palette.count; i++) colours->list[place_of(colours, palette.list[i])].use = i;
    for (size_t i = 0; i < (size_t)width * height; i++) {
      Colour c;
      memcpy(&c, pixels + 4 * i, 4);
      index[i] = i && !memcmp(pixels + 4 * i, pixels + 4 * i - 4, 4) ? index[i - 1] : colours->list[place_of(colours, c)].use;
    }
  } else { // what a pixel loses, its neighbours make up for: Floyd and Steinberg
    for (int i = 0; i < palette.count; i++) for (int k = 0; k < 4; k++) centres[k][i] = palette.list[i].c[k];
    fill_up(centres, palette.count);
    Nearest *nearest = best_nearest();
    float *errors = calloc((size_t)(width + 2) * 8, sizeof(float));
    if (!errors) goto end;
    for (int y = 0; y < height; y++) {
      float *now = errors + (y & 1) * (width + 2) * 4 + 4, *below = errors + (~y & 1) * (width + 2) * 4 + 4;
      memset(below - 4, 0, (width + 2) * 4 * sizeof(float));
      int step = y & 1 ? -1 : 1;
      for (int i = 0, x = step > 0 ? 0 : width - 1; i < width; i++, x += step) {
        const uint8_t *p = pixels + ((size_t)y * width + x) * 4;
        float c[4], loss, plain[4];
        for (int k = 0; k < 4; k++) {
          plain[k] = p[k];
          c[k] = p[k] + now[4 * x + k] * 0.75f;
          c[k] = c[k] < 0 ? 0 : c[k] > 255 ? 255 : c[k];
        }
        int at = nearest((const float (*)[256])centres, palette.count, c, &loss);
        float own[4] = {centres[0][at], centres[1][at], centres[2][at], centres[3][at]};
        int is_same = distance(plain, own) == 0;
        index[(size_t)y * width + x] = at;
        for (int k = 0; k < 4; k++) {
          float e = is_same ? 0 : c[k] - own[k];
          now[4 * (x + step) + k] += e * (7 / 16.0f);
          below[4 * (x - step) + k] += e * (3 / 16.0f);
          below[4 * x + k] += e * (5 / 16.0f);
          below[4 * (x + step) + k] += e * (1 / 16.0f);
        }
      }
    }
    free(errors);
  }
  int bits = palette.count <= 2 ? 1 : palette.count <= 4 ? 2 : palette.count <= 16 ? 4 : 8;
  size_t stride = ((size_t)width * bits + 7) / 8;
  if (bits < 8) { // several pixels in a byte: never ahead of where it reads
    for (int y = 0; y < height; y++) {
      uint8_t *row = index + y * stride;
      for (int x = 0; x < width; x += 8 / bits) {
        int byte = 0;
        for (int i = 0; i < 8 / bits; i++) byte |= (x + i < width ? index[(size_t)y * width + x + i] : 0) << (8 - bits * (i + 1));
        row[x * bits / 8] = byte;
      }
    }
  }
  result = write_png(index, width, height, 1, bits, &palette, extra, 0);
end:
  free(centres), free(index);
  return result;
}

static Bytes smaller(Bytes a, Bytes b) {
  if (!a.n || (b.n && b.n < a.n)) { free(a.p); return b; }
  free(b.p);
  return a;
}

// ---- WebP

static int webp_writer(const uint8_t *data, size_t n, const WebPPicture *picture) {
  put(picture->custom_ptr, data, n);
  return !((Out *)picture->custom_ptr)->failed;
}

static int webp_picture(WebPPicture *picture, const uint8_t *pixels, int width, int height, int channels, int lossless) {
  if (width > WEBP_MAX_DIMENSION || height > WEBP_MAX_DIMENSION || !WebPPictureInit(picture)) return 0;
  picture->use_argb = lossless;
  picture->width = width, picture->height = height;
  return channels == 4 ? WebPPictureImportRGBA(picture, pixels, width * 4) : WebPPictureImportRGB(picture, pixels, width * 3);
}
// `to`: how wide it has to be; 0: as it is. Frees the picture.
static Bytes write_webp(WebPPicture *picture, int lossless, int to) {
  Out out = {0};
  WebPConfig config;
  int ok = WebPConfigInit(&config);
  config.quality = 75, config.method = 6;
  if (lossless) WebPConfigLosslessPreset(&config, 6);
  picture->writer = webp_writer, picture->custom_ptr = &out;
  ok = ok && (!to || WebPPictureRescale(picture, to, 0)) && WebPEncode(&config, picture);
  WebPPictureFree(picture);
  if (!ok || out.failed) { free(out.p); return (Bytes){0}; }
  return (Bytes){out.p, out.n};
}

// A profile goes into a file of the longer form, which has its size up front
static Bytes with_profile(Bytes webp, const Out *profile, int width, int height) {
  // WebP has colours, and so no use for a profile of greys
  if (!webp.n || webp.n < 30 || profile->n < 20 || memcmp(profile->p + 16, "RGB ", 4)) return webp;
  Out out = {0};
  const uint8_t *rest = webp.p + 12;
  size_t n = webp.n - 12;
  int flags = 0x20;
  if (!memcmp(rest, "VP8X", 4)) flags |= rest[8], rest += 18, n -= 18;
  else if (!memcmp(rest, "VP8L", 4) && rest[12] & 0x10) flags |= 0x10;
  put(&out, "RIFF", 4), put32_little(&out, 4 + 18 + 8 + profile->n + (profile->n & 1) + n), put(&out, "WEBPVP8X", 8);
  put32_little(&out, 10), put32_little(&out, flags);
  put(&out, (uint8_t[]){width - 1, (width - 1) >> 8, (width - 1) >> 16, height - 1, (height - 1) >> 8, (height - 1) >> 16}, 6);
  put(&out, "ICCP", 4), put32_little(&out, profile->n), put(&out, profile->p, profile->n);
  if (profile->n & 1) put8(&out, 0);
  put(&out, rest, n);
  free(webp.p);
  if (out.failed) { free(out.p); return (Bytes){0}; }
  return (Bytes){out.p, out.n};
}

int webp_size(const uint8_t *p, size_t n, int *width, int *height) {
  if (n < 30 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WEBPVP8", 7)) return 0;
  if (p[15] == 'X') *width = 1 + (p[24] | p[25] << 8 | p[26] << 16), *height = 1 + (p[27] | p[28] << 8 | p[29] << 16);
  else if (p[15] == 'L') *width = 1 + (little32(p + 21) & 0x3fff), *height = 1 + (little32(p + 21) >> 14 & 0x3fff);
  else *width = (p[26] | p[27] << 8) & 0x3fff, *height = (p[28] | p[29] << 8) & 0x3fff;
  return 1;
}

// ---- All of it

// All sizes start from one picture, as its colours take a while to work out
typedef struct { const WebPPicture *picture; int to, apart, done; pthread_t id; Bytes made; } Webp;
static void *make_webp(void *arg) {
  Webp *w = arg;
  WebPPicture own;
  // libwebp writes to a picture with an alpha channel
  if (w->picture->a ? WebPPictureCopy(w->picture, &own) : w->picture->y && WebPPictureView(w->picture, 0, 0, w->picture->width, w->picture->height, &own)) w->made = write_webp(&own, 0, w->to);
  return NULL;
}
static void start_webp(Webp *w, int apart) { // libwebp takes little of the stack, but macOS gives 512 KB
  pthread_attr_t attributes;
  pthread_attr_init(&attributes);
  pthread_attr_setstacksize(&attributes, 8 << 20);
  w->apart = apart && !pthread_create(&w->id, &attributes, make_webp, w);
  pthread_attr_destroy(&attributes);
}
static Bytes finish_webp(Webp *w) {
  if (w->done++) return w->made;
  if (w->apart) pthread_join(w->id, NULL);
  else make_webp(w);
  return w->made;
}

static void start_sized(Webp *sized, Webp all, int apart) {
  for (int i = 0; i < SIZES; i++) {
    sized[i] = all, sized[i].to = WIDTHS[i];
    if (WIDTHS[i] <= all.picture->width * 0.8) start_webp(&sized[i], apart);
    else sized[i].to = 0;
  }
}
static void finish_sized(Webp *sized, const Out *profile, Shrunk *made) {
  for (int i = 0; i < SIZES; i++) {
    if (!sized[i].to) continue;
    int width, height;
    Bytes one = finish_webp(&sized[i]);
    if (webp_size(one.p, one.n, &width, &height)) one = with_profile(one, profile, width, height); // libwebp rounds the height
    if (one.n && one.n < made->webp.n * 0.9) made->sized[i] = one;
    else free(one.p);
  }
}

int image_shrink(const uint8_t *data, size_t size, int apart, int only_webp, Shrunk *made) {
  *made = (Shrunk){0};
  Bytes *same_kind = &made->same_kind, *webp = &made->webp;
  Webp sized[SIZES];
  WebPPicture picture = {0};
  Extra extra = {.orientation = 1};
  Out bare = {0};
  int is_png = size > 8 && !memcmp(data, PNG_START, 8), width, height, channels, done = 0;
  int is_jpeg = size > 4 && data[0] == 0xff && data[1] == 0xd8;
  if (size > INT32_MAX || (!is_png && !is_jpeg)) return 0;
  if (!stbi_info_from_memory(data, size, &width, &height, &channels) || (int64_t)width * height > MOST_PIXELS) return 0;
  // 16 by 16 pixels take 6 bits or more. With far fewer the size is a mistake,
  // and would cost a minute and gigabytes for nothing.
  if (is_jpeg && (int64_t)width * height / 1000 > (int64_t)size) return 0;
  if (is_png ? !read_png(data, size, &extra) : (channels = read_jpeg(data, size, &extra, &bare)) != 1 && channels != 3) {
    free(extra.profile.p), free(extra.chunks.p), free(bare.p);
    return 1; // it moves, or its colours are those of a printer
  }
  int had = is_png ? 4 : channels, ignored;
  uint8_t *pixels = stbi_load_from_memory(data, size, &width, &height, &ignored, had);
  if (pixels) pixels = turned(pixels, &width, &height, had, extra.orientation);
  if (pixels) done = 1;
  size_t count = pixels ? (size_t)width * height : 0;

  if (pixels && is_jpeg) {
    Webp lossy = {.picture = &picture};
    if (channels == 3 && !webp_picture(&picture, pixels, width, height, 3, 0)) WebPPictureFree(&picture);
    start_webp(&lossy, apart && channels == 3);
    if (channels == 3) start_sized(sized, lossy, apart);
    int is_used = !only_webp || channels != 3 || !finish_webp(&lossy).n;
    if (is_used) *same_kind = write_jpeg(pixels, width, height, channels, 85, &extra.profile);
    // Encoding once more loses a little: not for next to nothing
    if (is_used && extra.orientation == 1 && same_kind->n > bare.n * 0.9) {
      free(same_kind->p);
      *same_kind = bare.failed || bare.n >= size ? (Bytes){0} : (Bytes){bare.p, bare.n};
      if (same_kind->n) bare.p = NULL;
    }
    if (channels == 1) { // WebP has no grey
      uint8_t *grey = pixels;
      if ((pixels = malloc(count * 3))) for (size_t i = 0; i < count; i++) pixels[3 * i] = pixels[3 * i + 1] = pixels[3 * i + 2] = grey[i];
      free(grey);
      if (pixels && !webp_picture(&picture, pixels, width, height, 3, 0)) WebPPictureFree(&picture);
      if (pixels) start_sized(sized, lossy, apart);
    }
    if (pixels) *webp = with_profile(finish_webp(&lossy), &extra.profile, width, height), finish_sized(sized, &extra.profile, made);
  } else if (pixels) {
    int opaque = 1, grey = 1;
    for (size_t i = 0; i < count; i++) {
      uint8_t *p = pixels + 4 * i;
      if (!p[3]) memset(p, 0, 4); // nothing to see: all the same
      opaque &= p[3] == 255;
      grey &= p[0] == p[1] && p[1] == p[2];
    }
    Webp lossy = {.picture = &picture};
    if (!webp_picture(&picture, pixels, width, height, 4, 0)) WebPPictureFree(&picture);
    start_webp(&lossy, apart);
    start_sized(sized, lossy, apart);
    Colours colours = {0};
    int counted = count_colours(&colours, (const Colour *)pixels, count, only_webp ? 4096 : 32768, only_webp);
    if (only_webp) *webp = finish_webp(&lossy);
    if (!webp->n) {
      if (only_webp) counted = count_colours(&colours, (const Colour *)pixels, count, 32768, 0);
      int few = counted && colours.exact && colours.count <= 256;
      Bytes best = counted ? with_palette(pixels, width, height, &colours, &extra, 0) : (Bytes){0};
      if (few) best = smaller(best, with_palette(pixels, width, height, &colours, &extra, 1));
      if (!few || grey) {
        int plain = (grey ? 1 : 3) + !opaque;
        uint8_t *rows = malloc(count * plain);
        if (rows) {
          for (size_t i = 0; i < count; i++) {
            const uint8_t *p = pixels + 4 * i;
            uint8_t *o = rows + plain * i;
            *o++ = p[0];
            if (!grey) *o++ = p[1], *o++ = p[2];
            if (!opaque) *o = p[3];
          }
          best = smaller(best, write_png(rows, width, height, plain, 8, NULL, &extra, best.n));
        }
        free(rows);
      }
      if (best.n >= size) free(best.p), best = (Bytes){0};
      *same_kind = best;
    }
    *webp = finish_webp(&lossy);
    if (counted && colours.exact && colours.count <= 4096) {
      WebPPicture exact = {0};
      if (webp_picture(&exact, pixels, width, height, 4, 1)) *webp = smaller(*webp, write_webp(&exact, 1, 0));
      else WebPPictureFree(&exact);
    }
    *webp = with_profile(*webp, &extra.profile, width, height);
    finish_sized(sized, &extra.profile, made);
    free(colours.list), free(colours.heads);
  }
  WebPPictureFree(&picture);
  free(pixels), free(extra.profile.p), free(extra.chunks.p), free(bare.p);
  return done;
}
