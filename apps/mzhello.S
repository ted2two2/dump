.intel_syntax noprefix
.code16
.section .text
.global _start

_start:
    mov ax, 0x0000
    mov ds, ax
    mov dx, OFFSET FLAT:message
    mov ah, 0x09
    int 0x21
    mov ax, 0x4c00
    int 0x21

message:
    .ascii "Hello from a 16-bit DOS MZ executable!$"

.section .note.GNU-stack,"",@progbits
