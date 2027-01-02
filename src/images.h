// images.h: smaller versions of a photo or picture. See images.c.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define IMAGES_VERSION "2" // goes up when images.c makes other files: old ones are then made again

typedef struct { uint8_t *p; size_t n; } Bytes; // from malloc

// Of a PNG or JPEG: a smaller file of the same kind, and a WebP one. `n` is 0
// for one that is no use: the original is as small, or has to stay as it is,
// such as an animation. Returns 0 for a file that is broken or of another kind.
// `sized`: WebP as well, this wide. None for an image that is not much wider, or
// whose smaller version takes nearly as much.
// `only_webp`: one of the same kind is only made when there is no WebP.
// `apart`: all at the same time, when there are processors to spare.
#define SIZES 3
static const int WIDTHS[SIZES] = {480, 800, 1200};
typedef struct { Bytes same_kind, webp, sized[SIZES]; } Shrunk;
int image_shrink(const uint8_t *data, size_t size, int apart, int only_webp, Shrunk *made);
// The width and height of a WebP file; 0: it is none
int webp_size(const uint8_t *p, size_t n, int *width, int *height);
