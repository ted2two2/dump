.intel_syntax noprefix
.code16
.section .text
.global boot_start

boot_start:
    cli
    cld
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7c00
    sti
    mov byte ptr [boot_drive], dl
    mov ax, 0x1000
    mov es, ax
    mov byte ptr [cylinder], 0
    mov byte ptr [head], 0
    mov byte ptr [sector], 2
    mov word ptr [sectors_left], 128

load_next:
    mov ah, 0x02
    mov al, 1
    mov ch, byte ptr [cylinder]
    mov cl, byte ptr [sector]
    mov dh, byte ptr [head]
    mov dl, byte ptr [boot_drive]
    xor bx, bx
    int 0x13
    jc disk_error

    mov ax, es
    add ax, 0x20
    mov es, ax

    inc byte ptr [sector]
    cmp byte ptr [sector], 19
    jb sector_ready
    mov byte ptr [sector], 1
    inc byte ptr [head]
    cmp byte ptr [head], 2
    jb sector_ready
    mov byte ptr [head], 0
    inc byte ptr [cylinder]

sector_ready:
    dec word ptr [sectors_left]
    jnz load_next

    cli
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    ljmp 0x08, protected_entry

disk_error:
    mov si, disk_error_message
print_error:
    lodsb
    test al, al
    jz halt
    mov ah, 0x0e
    mov bx, 0x0007
    int 0x10
    jmp print_error
halt:
    cli
    hlt
    jmp halt

.align 8
gdt_start:
    .quad 0
    .quad 0x00cf9a000000ffff
    .quad 0x00cf92000000ffff
gdt_end:
gdt_descriptor:
    .word gdt_end - gdt_start - 1
    .long gdt_start

boot_drive:
    .byte 0
cylinder:
    .byte 0
head:
    .byte 0
sector:
    .byte 0
sectors_left:
    .word 0
disk_error_message:
    .asciz "NEON X86: disk read error"

.code32
protected_entry:
    cld
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x0000f000
    mov eax, 0x10000
    jmp eax
