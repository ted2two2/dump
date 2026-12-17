.intel_syntax noprefix
.code32
.section .text
.global _start
.extern kernel_main
.extern __bss_start
.extern __bss_end

_start:
    cli
    mov esp, 0x0000f000
    cld
    xor eax, eax
    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    rep stosb
    xor ebp, ebp
    call kernel_main
halt_forever:
    hlt
    jmp halt_forever

.section .note.GNU-stack,"",@progbits
