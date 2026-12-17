#ifndef NEON_SYSCALL_H
#define NEON_SYSCALL_H

typedef unsigned int syscall_u32;

struct syscall_registers {
    syscall_u32 edi;
    syscall_u32 esi;
    syscall_u32 ebp;
    syscall_u32 esp;
    syscall_u32 ebx;
    syscall_u32 edx;
    syscall_u32 ecx;
    syscall_u32 eax;
    syscall_u32 eip;
    syscall_u32 cs;
    syscall_u32 eflags;
};

enum {
    NEON_SYS_EXIT = 0,
    NEON_SYS_WRITE = 1,
    NEON_SYS_CALLS = 2,
    NEON_SYS_CLEAR = 3
};

void syscall_init(void);
void syscall_dispatch(struct syscall_registers *registers);
void syscall_run(const unsigned char *image, syscall_u32 size);
int syscall_last_exit_status(void);

#endif
