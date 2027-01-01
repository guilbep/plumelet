# int nearest_avx512(const float (*centres)[256], int count, const float *c, float *loss)
#
# The first of the centres that is the nearest to c[4], and the square of its
# distance. centres[0][i] to centres[3][i] are number i; up to the next multiple
# of 16 they are infinite. 16 centres a step, for processors with AVX-512.
#
# Not one multiply-add: that rounds otherwise than the C version.
#if defined(__x86_64__)
.intel_syntax noprefix
.section .rodata
.align 64
first16:  .long 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
sixteen:  .long 16
infinite: .long 0x7f800000
most:     .long 0x7fffffff

.text
.globl nearest_avx512
nearest_avx512:
    vbroadcastss zmm0, [rdx]
    vbroadcastss zmm1, [rdx + 4]
    vbroadcastss zmm2, [rdx + 8]
    vbroadcastss zmm3, [rdx + 12]
    vmovdqa32 zmm6, [rip + first16]         # the numbers of this step
    vpbroadcastd zmm8, [rip + sixteen]
    vbroadcastss zmm4, [rip + infinite]     # in each lane: the least until now
    vpxord zmm7, zmm7, zmm7                 # and its number
    xor eax, eax
1:  vmovups zmm9, [rdi + 4*rax]
    vmovups zmm10, [rdi + 4*rax + 1024]
    vmovups zmm11, [rdi + 4*rax + 2048]
    vmovups zmm12, [rdi + 4*rax + 3072]
    vsubps zmm9, zmm9, zmm0
    vsubps zmm10, zmm10, zmm1
    vsubps zmm11, zmm11, zmm2
    vsubps zmm12, zmm12, zmm3
    vmulps zmm9, zmm9, zmm9
    vmulps zmm10, zmm10, zmm10
    vmulps zmm11, zmm11, zmm11
    vmulps zmm12, zmm12, zmm12
    vaddps zmm9, zmm9, zmm10
    vaddps zmm9, zmm9, zmm11
    vaddps zmm9, zmm9, zmm12
    vcmpltps k1, zmm9, zmm4
    vminps zmm4, zmm9, zmm4
    vmovdqa32 zmm7{k1}, zmm6
    vpaddd zmm6, zmm6, zmm8
    add eax, 16
    cmp eax, esi
    jl 1b
    # The least of the lanes
    vextractf64x4 ymm9, zmm4, 1
    vminps ymm9, ymm9, ymm4
    vextractf128 xmm10, ymm9, 1
    vminps xmm9, xmm9, xmm10
    vpermilps xmm10, xmm9, 0x4e
    vminps xmm9, xmm9, xmm10
    vpermilps xmm10, xmm9, 0xb1
    vminps xmm9, xmm9, xmm10
    vmovss [rcx], xmm9
    # Of the lanes that have it, the least number
    vbroadcastss zmm9, xmm9
    vcmpeqps k1, zmm4, zmm9
    vpbroadcastd zmm10, [rip + most]
    vmovdqa32 zmm10{k1}, zmm7
    vextracti64x4 ymm9, zmm10, 1
    vpminsd ymm9, ymm9, ymm10
    vextracti128 xmm10, ymm9, 1
    vpminsd xmm9, xmm9, xmm10
    vpshufd xmm10, xmm9, 0x4e
    vpminsd xmm9, xmm9, xmm10
    vpshufd xmm10, xmm9, 0xb1
    vpminsd xmm9, xmm9, xmm10
    vmovd eax, xmm9
    vzeroupper
    ret
#endif
#if defined(__linux__)
.section .note.GNU-stack, "", %progbits
#endif
