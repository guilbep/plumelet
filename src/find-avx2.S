# const char *find_avx2(const char *p, size_t n, const char *what, size_t k)
#
# As find_avx512 (see there), for processors with AVX2: 32 places a step. The
# last step goes back to end where the text ends, and so sees some places twice.
# For 32 places or more.
#if defined(__x86_64__)
.intel_syntax noprefix
.text
.globl find_avx2
find_avx2:
    sub rsi, rcx                # the last place where it can start
    vpbroadcastb ymm0, [rdx]
    vpbroadcastb ymm1, [rdx + rcx - 1]
    lea r8, [rcx - 1]
    lea rsi, [rdi + rsi - 31]   # where the last step starts
2:  vpcmpeqb ymm2, ymm0, [rdi]
    vpcmpeqb ymm3, ymm1, [rdi + r8]
    vpand ymm2, ymm2, ymm3
    vpmovmskb eax, ymm2
    test eax, eax
    jnz 4f
3:  cmp rdi, rsi
    jae 9f
    add rdi, 32
    cmp rdi, rsi
    cmova rdi, rsi
    jmp 2b
4:  tzcnt r9d, eax              # a place: are those between right?
    add r9, rdi
    mov r10d, 1
7:  cmp r10, r8
    jae 8f
    movzx r11d, byte ptr [r9 + r10]
    inc r10
    cmp r11b, [rdx + r10 - 1]
    je 7b
    blsr eax, eax
    jnz 4b
    jmp 3b
8:  mov rax, r9
    vzeroupper
    ret
9:  xor eax, eax
    vzeroupper
    ret
#endif
#if defined(__linux__)
.section .note.GNU-stack, "", %progbits
#endif
