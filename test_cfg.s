.intel_syntax noprefix
.text

.globl main
main:
    push rbp
    mov rbp, rsp
    xor eax, eax

    mov eax, 11
    jmp .L_main_exit
.L_main_exit:
    mov rsp, rbp
    pop rbp
    ret

.section .note.GNU-stack,"",@progbits
