# int nearest_avx2(const float (*centres)[256], int count, const float *c, float *loss)
#
# As nearest_avx512 (see there), for processors with AVX2: 8 centres a step.
#if defined(__x86_64__)
.intel_syntax noprefix
.section .rodata
.align 32
first8:   .long 0, 1, 2, 3, 4, 5, 6, 7
eight:    .long 8
infinite: .long 0x7f800000
most:     .long 0x7fffffff

.text
.globl nearest_avx2
nearest_avx2:
    vbroadcastss ymm0, [rdx]
    vbroadcastss ymm1, [rdx + 4]
    vbroadcastss ymm2, [rdx + 8]
    vbroadcastss ymm3, [rdx + 12]
    vmovdqa ymm6, [rip + first8]
    vpbroadcastd ymm8, [rip + eight]
    vbroadcastss ymm4, [rip + infinite]
    vpxor xmm7, xmm7, xmm7
    xor eax, eax
1:  vmovups ymm9, [rdi + 4*rax]
    vmovups ymm10, [rdi + 4*rax + 1024]
    vmovups ymm11, [rdi + 4*rax + 2048]
    vmovups ymm12, [rdi + 4*rax + 3072]
    vsubps ymm9, ymm9, ymm0
    vsubps ymm10, ymm10, ymm1
    vsubps ymm11, ymm11, ymm2
    vsubps ymm12, ymm12, ymm3
    vmulps ymm9, ymm9, ymm9
    vmulps ymm10, ymm10, ymm10
    vmulps ymm11, ymm11, ymm11
    vmulps ymm12, ymm12, ymm12
    vaddps ymm9, ymm9, ymm10
    vaddps ymm9, ymm9, ymm11
    vaddps ymm9, ymm9, ymm12
    vcmpltps ymm5, ymm9, ymm4
    vminps ymm4, ymm9, ymm4
    vblendvps ymm7, ymm7, ymm6, ymm5
    vpaddd ymm6, ymm6, ymm8
    add eax, 8
    cmp eax, esi
    jl 1b
    vextractf128 xmm10, ymm4, 1
    vminps xmm9, xmm4, xmm10
    vpermilps xmm10, xmm9, 0x4e
    vminps xmm9, xmm9, xmm10
    vpermilps xmm10, xmm9, 0xb1
    vminps xmm9, xmm9, xmm10
    vmovss [rcx], xmm9
    vbroadcastss ymm9, xmm9
    vcmpeqps ymm5, ymm4, ymm9
    vpbroadcastd ymm10, [rip + most]
    vblendvps ymm9, ymm10, ymm7, ymm5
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
