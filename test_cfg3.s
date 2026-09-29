.intel_syntax noprefix
.text

.globl sum
sum:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    xor eax, eax

    mov DWORD PTR [rbp-8], edi
    mov eax, 0
    mov DWORD PTR [rbp-16], eax
    mov eax, 1
    mov DWORD PTR [rbp-24], eax
L1:
    mov eax, DWORD PTR [rbp-24]
    mov ecx, DWORD PTR [rbp-8]
    cmp eax, ecx
    jle L2
    jmp L3
L2:
    mov eax, DWORD PTR [rbp-16]
    mov ecx, DWORD PTR [rbp-24]
    add eax, ecx
    mov DWORD PTR [rbp-32], eax
    mov eax, DWORD PTR [rbp-32]
    mov DWORD PTR [rbp-16], eax
    mov eax, DWORD PTR [rbp-24]
    mov ecx, 1
    add eax, ecx
    mov DWORD PTR [rbp-40], eax
    mov eax, DWORD PTR [rbp-40]
    mov DWORD PTR [rbp-24], eax
    jmp L1
L3:
    mov eax, DWORD PTR [rbp-16]
    jmp .L_sum_exit
.L_sum_exit:
    mov rsp, rbp
    pop rbp
    ret

.globl main
main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    xor eax, eax

    mov edi, 10
    call sum
    mov DWORD PTR [rbp-8], eax
    mov eax, DWORD PTR [rbp-8]
    jmp .L_main_exit
.L_main_exit:
    mov rsp, rbp
    pop rbp
    ret

.section .note.GNU-stack,"",@progbits
