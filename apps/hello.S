.intel_syntax noprefix
.code32
.section .text
.global _start

_start:
    mov eax, 1
    call message_address
message:
    .ascii "Hello from a flat x86 executable!\n"
message_end:
message_address:
    pop ebx
    mov ecx, message_end - message
    mov edx, 0x0a
    int 0x80
    xor eax, eax
    xor ebx, ebx
    int 0x80
    jmp .

.section .note.GNU-stack,"",@progbits
