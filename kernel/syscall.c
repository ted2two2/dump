#include "syscall.h"
#include "mz.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define EXEC_ADDRESS 0x120000u
#define EXEC_CAPACITY 16384u
#define IDT_ENTRIES 256

struct idt_entry {
    u16 offset_low;
    u16 selector;
    u8 zero;
    u8 flags;
    u16 offset_high;
} __attribute__((packed));

struct idt_pointer {
    u16 limit;
    u32 base;
} __attribute__((packed));

static struct idt_entry idt[IDT_ENTRIES];
static syscall_u32 executable_size;
static syscall_u32 syscall_count;
static int program_active;
static int exit_status;

extern void syscall_interrupt_entry(void);
extern void syscall_exit_trampoline(void);
extern void console_write_n(const char *text, syscall_u32 length, u8 color);
extern void console_clear(void);

static void idt_set_gate(u32 vector, void (*handler)(void))
{
    u32 address = (u32)handler;
    idt[vector].offset_low = (u16)(address & 0xffff);
    idt[vector].selector = 0x08;
    idt[vector].zero = 0;
    idt[vector].flags = 0x8e;
    idt[vector].offset_high = (u16)(address >> 16);
}

void syscall_init(void)
{
    struct idt_pointer pointer;
    u32 i;
    for (i = 0; i < IDT_ENTRIES; ++i) {
        idt[i].offset_low = 0;
        idt[i].selector = 0;
        idt[i].zero = 0;
        idt[i].flags = 0;
        idt[i].offset_high = 0;
    }
    idt_set_gate(0x80, syscall_interrupt_entry);
    pointer.limit = sizeof(idt) - 1;
    pointer.base = (u32)idt;
    __asm__ volatile ("lidt %0" : : "m"(pointer));
}

void syscall_dispatch(struct syscall_registers *registers)
{
    ++syscall_count;
    switch (registers->eax) {
        case NEON_SYS_EXIT:
            if (!program_active) {
                registers->eax = (syscall_u32)-1;
                break;
            }
            exit_status = (int)registers->ebx;
            program_active = 0;
            registers->eip = (syscall_u32)syscall_exit_trampoline;
            break;
        case NEON_SYS_WRITE: {
            syscall_u32 offset = registers->ebx - EXEC_ADDRESS;
            if (!program_active || registers->ebx < EXEC_ADDRESS ||
                offset > executable_size || registers->ecx > executable_size - offset ||
                registers->edx > 15) {
                registers->eax = (syscall_u32)-1;
                break;
            }
            console_write_n((const char *)registers->ebx, registers->ecx, (u8)registers->edx);
            registers->eax = registers->ecx;
            break;
        }
        case NEON_SYS_CALLS:
            registers->eax = syscall_count;
            break;
        case NEON_SYS_CLEAR:
            console_clear();
            registers->eax = 0;
            break;
        default:
            registers->eax = (syscall_u32)-1;
            break;
    }
}

void syscall_run(const unsigned char *image, syscall_u32 size)
{
    syscall_u32 i;
    void (*entry)(void);
    volatile unsigned char *destination = (volatile unsigned char *)EXEC_ADDRESS;
    if (mz_is_executable(image, size)) {
        int code = 0;
        int result = mz_run(image, size, &code);
        exit_status = result == MZ_OK ? code : result;
        return;
    }
    if (!image || size == 0 || size > EXEC_CAPACITY) {
        exit_status = -1;
        return;
    }
    for (i = 0; i < size; ++i) destination[i] = image[i];
    executable_size = size;
    exit_status = 0;
    program_active = 1;
    entry = (void (*)(void))EXEC_ADDRESS;
    entry();
    program_active = 0;
}

int syscall_last_exit_status(void)
{
    return exit_status;
}
