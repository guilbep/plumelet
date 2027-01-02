// cpu.h: what an x86 processor has, and the system lets us use
#pragma once
// glibc asked already when the program started. Asking again is slow in a virtual
// machine: each question stops it.
#ifdef __x86_64__
#ifdef __linux__
#include <features.h> // tells which glibc this is
#endif
#if defined(__GLIBC_PREREQ) && !defined(__TINYC__)
#if __GLIBC_PREREQ(2, 33)
#include <sys/platform/x86.h>
// As its CPU_FEATURE_ACTIVE(), which shifts a signed 1 by 31
static inline int cpu_has(unsigned feature) {
  const struct cpuid_feature *leaf = __x86_get_cpuid_feature_leaf(feature / 128);
  return leaf->active_array[feature % 128 / 32] >> feature % 32 & 1;
}
#define CPU_HAS(name, NAME) cpu_has(x86_cpu_##NAME)
#endif
#endif
#ifndef CPU_HAS
#define CPU_HAS(name, NAME) (__builtin_cpu_init(), __builtin_cpu_supports(name))
#endif
#endif
