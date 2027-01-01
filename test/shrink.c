// shrink.c: `shrink <image> <smaller> <webp>`: what images.c makes of one file
#include "images.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  FILE *in = argc == 4 ? fopen(argv[1], "rb") : NULL;
  if (!in) return 2;
  fseek(in, 0, SEEK_END);
  size_t size = ftell(in);
  uint8_t *data = malloc(size + !size); // no more: reading past the end shows
  rewind(in);
  if (fread(data, 1, size, in) != size) return 2;
  fclose(in);
  Bytes made[2];
  if (!image_shrink(data, size, getenv("ONE_THREAD") == NULL, &made[0], &made[1])) { free(data); return 1; }
  for (int i = 0; i < 2; i++) {
    FILE *out = fopen(argv[2 + i], "wb");
    if (!out || (made[i].n && fwrite(made[i].p, 1, made[i].n, out) != made[i].n) || fclose(out)) return 2;
    free(made[i].p);
  }
  free(data);
  return 0;
}
