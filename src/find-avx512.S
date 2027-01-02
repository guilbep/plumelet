# const char *find_avx512(const char *p, size_t n, const char *what, size_t k)
#
# As memmem, for `what` of 2 characters or more: the first place, or NULL. Its
# first and its last character are compared at 64 places a step; where both are
# right, the others one at a time. A mask keeps the last step inside the text.
# For processors with AVX-512 BW and BMI2.
#if defined(__x86_64__)
.intel_syntax noprefix
.text
.globl find_avx512
find_avx512:
    sub rsi, rcx
    jb 9f
    inc rsi                     # places where it can start
    vpbroadcastb zmm0, [rdx]
    vpbroadcastb zmm1, [rdx + rcx - 1]
    lea r8, [rdi + rcx - 1]     # the last character of the first place
    sub r8, rdi
1:  cmp rsi, 64
    jb 5f
2:  vpcmpeqb k1, zmm0, [rdi]
    vpcmpeqb k1{k1}, zmm1, [rdi + r8]
    kmovq rax, k1
    test rax, rax
    jnz 4f
3:  add rdi, 64
    sub rsi, 64
    cmp rsi, 64
    jae 2b
5:  test rsi, rsi
    jz 9f
    mov eax, -1
    bzhi eax, eax, esi          # of 32 places or less
    cmp esi, 32
    jb 6f
    mov rax, -1
    bzhi rax, rax, rsi
6:  kmovq k2, rax
    vmovdqu8 zmm2{k2}{z}, [rdi]
    vmovdqu8 zmm3{k2}{z}, [rdi + r8]
    vpcmpeqb k1{k2}, zmm0, zmm2
    vpcmpeqb k1{k1}, zmm1, zmm3
    kmovq rax, k1
    mov esi, 64                 # the last step
    test rax, rax
    jz 9f
4:  tzcnt r9, rax               # a place: are those between right?
    add r9, rdi
    mov r10d, 1
7:  cmp r10, r8
    jae 8f
    movzx r11d, byte ptr [r9 + r10]
    inc r10
    cmp r11b, [rdx + r10 - 1]
    je 7b
    blsr rax, rax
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
