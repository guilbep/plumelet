// nearest.c: `nearest [seconds]`: the assembly that looks for the nearest colour
// gives what the C does, to the last bit. Then how long each takes.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef int Nearest(const float (*centres)[256], int count, const float *c, float *loss);
Nearest nearest_c, nearest_avx2, nearest_avx512, nearest_neon;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

int main(int argc, char **argv) {
  struct { const char *name; Nearest *f; } ways[3] = {{"C", nearest_c}};
  int count = 1;
#if defined(__x86_64__)
  __builtin_cpu_init();
  if (__builtin_cpu_supports("avx2")) ways[count].name = "AVX2", ways[count++].f = nearest_avx2;
  if (__builtin_cpu_supports("avx512f")) ways[count].name = "AVX-512", ways[count++].f = nearest_avx512;
#elif defined(__aarch64__)
  ways[count].name = "NEON", ways[count++].f = nearest_neon;
#endif
  static float centres[4][256];
  float c[4], loss[3];
  long tries = 0;
  for (double stop = now() + (argc > 1 ? atof(argv[1]) : 2); now() < stop;) {
    int n = 1 + rand() % 256, steps = rand() % 2 ? 256 : 1 + rand() % 6; // few steps: many as near
    for (int i = 0; i < 256; i++) for (int k = 0; k < 4; k++) centres[k][i] = i < n ? rand() % steps : INFINITY;
    for (int t = 0; t < 200; t++, tries++) {
      for (int k = 0; k < 4; k++) c[k] = rand() % 3 ? rand() % steps : rand() % 4081 / 16.0f + rand() % 100 / 99.0f;
      int first = 0;
      for (int w = 0; w < count; w++) {
        int found = ways[w].f((const float (*)[256])centres, n, c, &loss[w]);
        if (!w) first = found;
        else if (found != first || memcmp(&loss[w], &loss[0], 4)) return printf("%s: %d, not %d, of %d\n", ways[w].name, found, first, n), 1;
      }
    }
  }
  printf("%ld searches: the same\n", tries);
  for (int i = 0; i < 256; i++) for (int k = 0; k < 4; k++) centres[k][i] = rand() % 256;
  for (int w = 0; w < count; w++) {
    double start = now();
    int sum = 0;
    for (int i = 0; i < 500000; i++) c[i & 3] = (i * 37) & 255, sum += ways[w].f((const float (*)[256])centres, 256, c, loss);
    printf("%-8s %6.1f ns for 256 colours (%d)\n", ways[w].name, (now() - start) * 2000, sum & 1);
  }
  return 0;
}
