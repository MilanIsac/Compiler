.intel_syntax noprefix
.text

.globl abs
abs:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    xor eax, eax

    mov DWORD PTR [rbp-8], edi
    mov eax, DWORD PTR [rbp-8]
    mov ecx, 0
    cmp eax, ecx
    jl L1
    jmp L2
L1:
    mov eax, 0
    mov ecx, DWORD PTR [rbp-8]
    sub eax, ecx
    mov DWORD PTR [rbp-16], eax
    mov eax, DWORD PTR [rbp-16]
    jmp .L_abs_exit
L2:
    mov eax, DWORD PTR [rbp-8]
    jmp .L_abs_exit
.L_abs_exit:
    mov rsp, rbp
    pop rbp
    ret

.globl main
main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    xor eax, eax

    mov edi, -5
    call abs
    mov DWORD PTR [rbp-8], eax
    mov eax, DWORD PTR [rbp-8]
    jmp .L_main_exit
.L_main_exit:
    mov rsp, rbp
    pop rbp
    ret

.section .note.GNU-stack,"",@progbits
