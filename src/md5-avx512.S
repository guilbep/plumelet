// md5-avx512.S: MD5 of whole blocks. `vpternlogd` does each of its four functions
// in one step and `vprold` turns in one, so a round waits for 4 and not 5 others.
//
//   void md5_avx512(uint32_t state[4], const unsigned char *data, size_t blocks);
#ifdef __x86_64__
  .intel_syntax noprefix

// a = b + ((a + f(b, c, d) + word + constant) turned left by `by`); `f`: the table
// of the function, as vpternlogd takes it
.macro STEP f, a, b, c, d, word, by, constant
  vmovd xmm4, [rsi + 4 * \word]
  vpaddd xmm\a, xmm\a, [rax + 16 * \constant]
  vmovdqa xmm5, xmm\d
  vpaddd xmm\a, xmm\a, xmm4
  vpternlogd xmm5, xmm\c, xmm\b, \f
  vpaddd xmm\a, xmm\a, xmm5
  vprold xmm\a, xmm\a, \by
  vpaddd xmm\a, xmm\a, xmm\b
.endm
// Four steps, after which each register has its old part again
.macro FOUR f, first, w0, w1, w2, w3, by0, by1, by2, by3
  STEP \f, 0, 1, 2, 3, \w0, \by0, (\first)
  STEP \f, 3, 0, 1, 2, \w1, \by1, (\first + 1)
  STEP \f, 2, 3, 0, 1, \w2, \by2, (\first + 2)
  STEP \f, 1, 2, 3, 0, \w3, \by3, (\first + 3)
.endm

  .text
  .globl md5_avx512
  .type md5_avx512, @function
  .balign 64
md5_avx512:
  vmovd xmm0, [rdi]
  vmovd xmm1, [rdi + 4]
  vmovd xmm2, [rdi + 8]
  vmovd xmm3, [rdi + 12]
  lea rax, [rip + steps]
  test rdx, rdx
  jz 2f
  .balign 32
1:
  vmovdqa32 xmm16, xmm0
  vmovdqa32 xmm17, xmm1
  vmovdqa32 xmm18, xmm2
  vmovdqa32 xmm19, xmm3
  FOUR 0xd8, 0, 0, 1, 2, 3, 7, 12, 17, 22
  FOUR 0xd8, 4, 4, 5, 6, 7, 7, 12, 17, 22
  FOUR 0xd8, 8, 8, 9, 10, 11, 7, 12, 17, 22
  FOUR 0xd8, 12, 12, 13, 14, 15, 7, 12, 17, 22
  FOUR 0xac, 16, 1, 6, 11, 0, 5, 9, 14, 20
  FOUR 0xac, 20, 5, 10, 15, 4, 5, 9, 14, 20
  FOUR 0xac, 24, 9, 14, 3, 8, 5, 9, 14, 20
  FOUR 0xac, 28, 13, 2, 7, 12, 5, 9, 14, 20
  FOUR 0x96, 32, 5, 8, 11, 14, 4, 11, 16, 23
  FOUR 0x96, 36, 1, 4, 7, 10, 4, 11, 16, 23
  FOUR 0x96, 40, 13, 0, 3, 6, 4, 11, 16, 23
  FOUR 0x96, 44, 9, 12, 15, 2, 4, 11, 16, 23
  FOUR 0x63, 48, 0, 7, 14, 5, 6, 10, 15, 21
  FOUR 0x63, 52, 12, 3, 10, 1, 6, 10, 15, 21
  FOUR 0x63, 56, 8, 15, 6, 13, 6, 10, 15, 21
  FOUR 0x63, 60, 4, 11, 2, 9, 6, 10, 15, 21
  vpaddd xmm0, xmm0, xmm16
  vpaddd xmm1, xmm1, xmm17
  vpaddd xmm2, xmm2, xmm18
  vpaddd xmm3, xmm3, xmm19
  add rsi, 64
  dec rdx
  jnz 1b
2:
  vmovd [rdi], xmm0
  vmovd [rdi + 4], xmm1
  vmovd [rdi + 8], xmm2
  vmovd [rdi + 12], xmm3
  ret
  .size md5_avx512, . - md5_avx512

  .section .rodata
  .balign 64
steps: // one in each 16 bytes
  .long 0xd76aa478, 0, 0, 0, 0xe8c7b756, 0, 0, 0
  .long 0x242070db, 0, 0, 0, 0xc1bdceee, 0, 0, 0
  .long 0xf57c0faf, 0, 0, 0, 0x4787c62a, 0, 0, 0
  .long 0xa8304613, 0, 0, 0, 0xfd469501, 0, 0, 0
  .long 0x698098d8, 0, 0, 0, 0x8b44f7af, 0, 0, 0
  .long 0xffff5bb1, 0, 0, 0, 0x895cd7be, 0, 0, 0
  .long 0x6b901122, 0, 0, 0, 0xfd987193, 0, 0, 0
  .long 0xa679438e, 0, 0, 0, 0x49b40821, 0, 0, 0
  .long 0xf61e2562, 0, 0, 0, 0xc040b340, 0, 0, 0
  .long 0x265e5a51, 0, 0, 0, 0xe9b6c7aa, 0, 0, 0
  .long 0xd62f105d, 0, 0, 0, 0x02441453, 0, 0, 0
  .long 0xd8a1e681, 0, 0, 0, 0xe7d3fbc8, 0, 0, 0
  .long 0x21e1cde6, 0, 0, 0, 0xc33707d6, 0, 0, 0
  .long 0xf4d50d87, 0, 0, 0, 0x455a14ed, 0, 0, 0
  .long 0xa9e3e905, 0, 0, 0, 0xfcefa3f8, 0, 0, 0
  .long 0x676f02d9, 0, 0, 0, 0x8d2a4c8a, 0, 0, 0
  .long 0xfffa3942, 0, 0, 0, 0x8771f681, 0, 0, 0
  .long 0x6d9d6122, 0, 0, 0, 0xfde5380c, 0, 0, 0
  .long 0xa4beea44, 0, 0, 0, 0x4bdecfa9, 0, 0, 0
  .long 0xf6bb4b60, 0, 0, 0, 0xbebfbc70, 0, 0, 0
  .long 0x289b7ec6, 0, 0, 0, 0xeaa127fa, 0, 0, 0
  .long 0xd4ef3085, 0, 0, 0, 0x04881d05, 0, 0, 0
  .long 0xd9d4d039, 0, 0, 0, 0xe6db99e5, 0, 0, 0
  .long 0x1fa27cf8, 0, 0, 0, 0xc4ac5665, 0, 0, 0
  .long 0xf4292244, 0, 0, 0, 0x432aff97, 0, 0, 0
  .long 0xab9423a7, 0, 0, 0, 0xfc93a039, 0, 0, 0
  .long 0x655b59c3, 0, 0, 0, 0x8f0ccc92, 0, 0, 0
  .long 0xffeff47d, 0, 0, 0, 0x85845dd1, 0, 0, 0
  .long 0x6fa87e4f, 0, 0, 0, 0xfe2ce6e0, 0, 0, 0
  .long 0xa3014314, 0, 0, 0, 0x4e0811a1, 0, 0, 0
  .long 0xf7537e82, 0, 0, 0, 0xbd3af235, 0, 0, 0
  .long 0x2ad7d2bb, 0, 0, 0, 0xeb86d391, 0, 0, 0
#endif
#ifdef __linux__
  .section .note.GNU-stack,"",%progbits
#endif
