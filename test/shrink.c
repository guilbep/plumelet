// shrink.c: `shrink <image> <smaller> <webp>`: what images.c makes of one file;
// the smaller sizes are in <webp>-480 and so on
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
  Shrunk shrunk;
  if (!image_shrink(data, size, getenv("ONE_THREAD") == NULL, getenv("ONLY_WEBP") != NULL, &shrunk)) { free(data); return 1; }
  Bytes made[2 + SIZES] = {shrunk.same_kind, shrunk.webp};
  for (int i = 0; i < 2 + SIZES; i++) {
    char name[4096];
    if (i < 2) snprintf(name, sizeof(name), "%s", argv[2 + i]);
    else made[i] = shrunk.sized[i - 2], snprintf(name, sizeof(name), "%s-%d", argv[3], WIDTHS[i - 2]);
    FILE *out = fopen(name, "wb");
    if (!out || (made[i].n && fwrite(made[i].p, 1, made[i].n, out) != made[i].n) || fclose(out)) return 2;
    free(made[i].p);
  }
  free(data);
  return 0;
}
