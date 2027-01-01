// images.h: smaller versions of a photo or picture. See images.c.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define IMAGES_VERSION "1" // goes up when images.c makes other files: old ones are then made again

typedef struct { uint8_t *p; size_t n; } Bytes; // from malloc

// Of a PNG or JPEG: a smaller file of the same kind, and a WebP one. `n` is 0
// for one that is no use: the original is as small, or has to stay as it is,
// such as an animation. Returns 0 for a file that is broken or of another kind.
// `two`: both at the same time, when there is a processor to spare.
int image_shrink(const uint8_t *data, size_t size, int two, Bytes *same_kind, Bytes *webp);
