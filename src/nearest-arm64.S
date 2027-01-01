// int nearest_neon(const float (*centres)[256], int count, const float *c, float *loss)
//
// As nearest_avx512 (see there), for ARM: 4 centres a step.
#if defined(__aarch64__)
#if defined(__APPLE__)
#define NAME(x) _##x
#else
#define NAME(x) x
#endif
.text
.align 4
Lfirst4: .long 0, 1, 2, 3
.globl NAME(nearest_neon)
NAME(nearest_neon):
    ld4r {v0.4s, v1.4s, v2.4s, v3.4s}, [x2]
    adr x4, Lfirst4
    ldr q6, [x4]
    movi v16.4s, #4
    mov w5, #0x7f800000
    dup v4.4s, w5                   // in each lane: the least until now
    movi v7.4s, #0                  // and its number
    add x6, x0, #1024
    add x7, x0, #2048
    add x8, x0, #3072
1:  ldr q17, [x0], #16
    ldr q18, [x6], #16
    ldr q19, [x7], #16
    ldr q20, [x8], #16
    fsub v17.4s, v17.4s, v0.4s
    fsub v18.4s, v18.4s, v1.4s
    fsub v19.4s, v19.4s, v2.4s
    fsub v20.4s, v20.4s, v3.4s
    fmul v17.4s, v17.4s, v17.4s
    fmul v18.4s, v18.4s, v18.4s
    fmul v19.4s, v19.4s, v19.4s
    fmul v20.4s, v20.4s, v20.4s
    fadd v17.4s, v17.4s, v18.4s
    fadd v17.4s, v17.4s, v19.4s
    fadd v17.4s, v17.4s, v20.4s
    fcmgt v5.4s, v4.4s, v17.4s
    fmin v4.4s, v4.4s, v17.4s
    bit v7.16b, v6.16b, v5.16b
    add v6.4s, v6.4s, v16.4s
    subs w1, w1, #4
    b.gt 1b
    fminv s17, v4.4s
    str s17, [x3]
    dup v17.4s, v17.s[0]
    fcmeq v5.4s, v4.4s, v17.4s
    orn v7.16b, v7.16b, v5.16b      // the others: the most there is
    uminv s7, v7.4s
    fmov w0, s7
    ret
#endif
#if defined(__linux__)
.section .note.GNU-stack, "", %progbits
#endif
