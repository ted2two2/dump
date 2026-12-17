.intel_syntax noprefix
.code32
.section .text
.global syscall_interrupt_entry
.global syscall_exit_trampoline
.extern syscall_dispatch

syscall_interrupt_entry:
    pusha
    push esp
    call syscall_dispatch
    add esp, 4
    popa
    iret

syscall_exit_trampoline:
    ret

.section .note.GNU-stack,"",@progbits
