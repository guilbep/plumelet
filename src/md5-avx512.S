// md5-avx512.S: MD5 of whole blocks. `vpternlogd` does each of its four functions
// in one step and `vprold` turns in one, so a round waits for 4 and not 5 others.
//
//   void md5_avx512(uint32_t state[4], const unsigned char *data, size_t blocks);
#ifdef __x86_64__
  .intel_syntax noprefix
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
  vmovd xmm4, [rsi + 0]
  vpaddd xmm0, xmm0, [rax + 0]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xd8
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 7
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 4]
  vpaddd xmm3, xmm3, [rax + 16]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xd8
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 12
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 8]
  vpaddd xmm2, xmm2, [rax + 32]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xd8
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 17
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 12]
  vpaddd xmm1, xmm1, [rax + 48]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xd8
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 22
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 16]
  vpaddd xmm0, xmm0, [rax + 64]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xd8
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 7
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 20]
  vpaddd xmm3, xmm3, [rax + 80]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xd8
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 12
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 24]
  vpaddd xmm2, xmm2, [rax + 96]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xd8
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 17
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 28]
  vpaddd xmm1, xmm1, [rax + 112]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xd8
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 22
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 32]
  vpaddd xmm0, xmm0, [rax + 128]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xd8
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 7
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 36]
  vpaddd xmm3, xmm3, [rax + 144]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xd8
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 12
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 40]
  vpaddd xmm2, xmm2, [rax + 160]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xd8
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 17
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 44]
  vpaddd xmm1, xmm1, [rax + 176]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xd8
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 22
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 48]
  vpaddd xmm0, xmm0, [rax + 192]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xd8
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 7
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 52]
  vpaddd xmm3, xmm3, [rax + 208]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xd8
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 12
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 56]
  vpaddd xmm2, xmm2, [rax + 224]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xd8
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 17
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 60]
  vpaddd xmm1, xmm1, [rax + 240]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xd8
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 22
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 4]
  vpaddd xmm0, xmm0, [rax + 256]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xac
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 5
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 24]
  vpaddd xmm3, xmm3, [rax + 272]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xac
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 9
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 44]
  vpaddd xmm2, xmm2, [rax + 288]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xac
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 14
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 0]
  vpaddd xmm1, xmm1, [rax + 304]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xac
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 20
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 20]
  vpaddd xmm0, xmm0, [rax + 320]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xac
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 5
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 40]
  vpaddd xmm3, xmm3, [rax + 336]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xac
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 9
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 60]
  vpaddd xmm2, xmm2, [rax + 352]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xac
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 14
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 16]
  vpaddd xmm1, xmm1, [rax + 368]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xac
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 20
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 36]
  vpaddd xmm0, xmm0, [rax + 384]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xac
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 5
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 56]
  vpaddd xmm3, xmm3, [rax + 400]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xac
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 9
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 12]
  vpaddd xmm2, xmm2, [rax + 416]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xac
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 14
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 32]
  vpaddd xmm1, xmm1, [rax + 432]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xac
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 20
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 52]
  vpaddd xmm0, xmm0, [rax + 448]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0xac
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 5
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 8]
  vpaddd xmm3, xmm3, [rax + 464]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0xac
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 9
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 28]
  vpaddd xmm2, xmm2, [rax + 480]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0xac
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 14
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 48]
  vpaddd xmm1, xmm1, [rax + 496]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0xac
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 20
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 20]
  vpaddd xmm0, xmm0, [rax + 512]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x96
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 4
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 32]
  vpaddd xmm3, xmm3, [rax + 528]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x96
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 11
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 44]
  vpaddd xmm2, xmm2, [rax + 544]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x96
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 16
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 56]
  vpaddd xmm1, xmm1, [rax + 560]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x96
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 23
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 4]
  vpaddd xmm0, xmm0, [rax + 576]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x96
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 4
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 16]
  vpaddd xmm3, xmm3, [rax + 592]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x96
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 11
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 28]
  vpaddd xmm2, xmm2, [rax + 608]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x96
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 16
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 40]
  vpaddd xmm1, xmm1, [rax + 624]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x96
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 23
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 52]
  vpaddd xmm0, xmm0, [rax + 640]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x96
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 4
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 0]
  vpaddd xmm3, xmm3, [rax + 656]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x96
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 11
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 12]
  vpaddd xmm2, xmm2, [rax + 672]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x96
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 16
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 24]
  vpaddd xmm1, xmm1, [rax + 688]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x96
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 23
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 36]
  vpaddd xmm0, xmm0, [rax + 704]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x96
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 4
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 48]
  vpaddd xmm3, xmm3, [rax + 720]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x96
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 11
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 60]
  vpaddd xmm2, xmm2, [rax + 736]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x96
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 16
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 8]
  vpaddd xmm1, xmm1, [rax + 752]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x96
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 23
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 0]
  vpaddd xmm0, xmm0, [rax + 768]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x63
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 6
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 28]
  vpaddd xmm3, xmm3, [rax + 784]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x63
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 10
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 56]
  vpaddd xmm2, xmm2, [rax + 800]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x63
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 15
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 20]
  vpaddd xmm1, xmm1, [rax + 816]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x63
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 21
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 48]
  vpaddd xmm0, xmm0, [rax + 832]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x63
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 6
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 12]
  vpaddd xmm3, xmm3, [rax + 848]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x63
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 10
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 40]
  vpaddd xmm2, xmm2, [rax + 864]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x63
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 15
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 4]
  vpaddd xmm1, xmm1, [rax + 880]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x63
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 21
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 32]
  vpaddd xmm0, xmm0, [rax + 896]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x63
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 6
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 60]
  vpaddd xmm3, xmm3, [rax + 912]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x63
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 10
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 24]
  vpaddd xmm2, xmm2, [rax + 928]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x63
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 15
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 52]
  vpaddd xmm1, xmm1, [rax + 944]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x63
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 21
  vpaddd xmm1, xmm1, xmm2
  vmovd xmm4, [rsi + 16]
  vpaddd xmm0, xmm0, [rax + 960]
  vmovdqa xmm5, xmm3
  vpaddd xmm0, xmm0, xmm4
  vpternlogd xmm5, xmm2, xmm1, 0x63
  vpaddd xmm0, xmm0, xmm5
  vprold xmm0, xmm0, 6
  vpaddd xmm0, xmm0, xmm1
  vmovd xmm4, [rsi + 44]
  vpaddd xmm3, xmm3, [rax + 976]
  vmovdqa xmm5, xmm2
  vpaddd xmm3, xmm3, xmm4
  vpternlogd xmm5, xmm1, xmm0, 0x63
  vpaddd xmm3, xmm3, xmm5
  vprold xmm3, xmm3, 10
  vpaddd xmm3, xmm3, xmm0
  vmovd xmm4, [rsi + 8]
  vpaddd xmm2, xmm2, [rax + 992]
  vmovdqa xmm5, xmm1
  vpaddd xmm2, xmm2, xmm4
  vpternlogd xmm5, xmm0, xmm3, 0x63
  vpaddd xmm2, xmm2, xmm5
  vprold xmm2, xmm2, 15
  vpaddd xmm2, xmm2, xmm3
  vmovd xmm4, [rsi + 36]
  vpaddd xmm1, xmm1, [rax + 1008]
  vmovdqa xmm5, xmm0
  vpaddd xmm1, xmm1, xmm4
  vpternlogd xmm5, xmm3, xmm2, 0x63
  vpaddd xmm1, xmm1, xmm5
  vprold xmm1, xmm1, 21
  vpaddd xmm1, xmm1, xmm2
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
steps:
  .long 0xd76aa478, 0, 0, 0
  .long 0xe8c7b756, 0, 0, 0
  .long 0x242070db, 0, 0, 0
  .long 0xc1bdceee, 0, 0, 0
  .long 0xf57c0faf, 0, 0, 0
  .long 0x4787c62a, 0, 0, 0
  .long 0xa8304613, 0, 0, 0
  .long 0xfd469501, 0, 0, 0
  .long 0x698098d8, 0, 0, 0
  .long 0x8b44f7af, 0, 0, 0
  .long 0xffff5bb1, 0, 0, 0
  .long 0x895cd7be, 0, 0, 0
  .long 0x6b901122, 0, 0, 0
  .long 0xfd987193, 0, 0, 0
  .long 0xa679438e, 0, 0, 0
  .long 0x49b40821, 0, 0, 0
  .long 0xf61e2562, 0, 0, 0
  .long 0xc040b340, 0, 0, 0
  .long 0x265e5a51, 0, 0, 0
  .long 0xe9b6c7aa, 0, 0, 0
  .long 0xd62f105d, 0, 0, 0
  .long 0x2441453, 0, 0, 0
  .long 0xd8a1e681, 0, 0, 0
  .long 0xe7d3fbc8, 0, 0, 0
  .long 0x21e1cde6, 0, 0, 0
  .long 0xc33707d6, 0, 0, 0
  .long 0xf4d50d87, 0, 0, 0
  .long 0x455a14ed, 0, 0, 0
  .long 0xa9e3e905, 0, 0, 0
  .long 0xfcefa3f8, 0, 0, 0
  .long 0x676f02d9, 0, 0, 0
  .long 0x8d2a4c8a, 0, 0, 0
  .long 0xfffa3942, 0, 0, 0
  .long 0x8771f681, 0, 0, 0
  .long 0x6d9d6122, 0, 0, 0
  .long 0xfde5380c, 0, 0, 0
  .long 0xa4beea44, 0, 0, 0
  .long 0x4bdecfa9, 0, 0, 0
  .long 0xf6bb4b60, 0, 0, 0
  .long 0xbebfbc70, 0, 0, 0
  .long 0x289b7ec6, 0, 0, 0
  .long 0xeaa127fa, 0, 0, 0
  .long 0xd4ef3085, 0, 0, 0
  .long 0x4881d05, 0, 0, 0
  .long 0xd9d4d039, 0, 0, 0
  .long 0xe6db99e5, 0, 0, 0
  .long 0x1fa27cf8, 0, 0, 0
  .long 0xc4ac5665, 0, 0, 0
  .long 0xf4292244, 0, 0, 0
  .long 0x432aff97, 0, 0, 0
  .long 0xab9423a7, 0, 0, 0
  .long 0xfc93a039, 0, 0, 0
  .long 0x655b59c3, 0, 0, 0
  .long 0x8f0ccc92, 0, 0, 0
  .long 0xffeff47d, 0, 0, 0
  .long 0x85845dd1, 0, 0, 0
  .long 0x6fa87e4f, 0, 0, 0
  .long 0xfe2ce6e0, 0, 0, 0
  .long 0xa3014314, 0, 0, 0
  .long 0x4e0811a1, 0, 0, 0
  .long 0xf7537e82, 0, 0, 0
  .long 0xbd3af235, 0, 0, 0
  .long 0x2ad7d2bb, 0, 0, 0
  .long 0xeb86d391, 0, 0, 0
#endif
#ifdef __linux__
  .section .note.GNU-stack,"",%progbits
#endif
