#include "programs.h"

extern void console_write(const char *text, unsigned char color);
extern void console_write_line(const char *text, unsigned char color);

static void app_neofetch(void)
{
    console_write_line("      /\\       NEON//X86", 0x0b);
    console_write_line("     /  \\      Kernel: 0.1.0 x86", 0x0f);
    console_write_line("    /++++\\     Host: NX-01 BIOS machine", 0x0d);
    console_write_line("   /  ()  \\    Mode: 32-bit protected mode", 0x0a);
    console_write_line("  /________\\   Shell: neon-shell", 0x07);
}

static void app_matrix(void)
{
    console_write_line("01001110 01000101 01001111 01001110", 0x0a);
    console_write_line("  SIGNAL LOCKED  //  CHANNEL SECURE", 0x0b);
    console_write_line("01011000 00110011 00110110 00110100", 0x0d);
}

static void app_about(void)
{
    console_write_line("NEON//X86 is a small, freestanding x86 operating system.", 0x0b);
    console_write_line("Booted from BIOS. Running directly on the machine.", 0x0f);
    console_write_line("No browser. No hosted runtime. Just the machine.", 0x0a);
}

static const struct program programs[] = {
    { "neofetch", "System identity and hardware information", app_neofetch },
    { "matrix", "Print a secure-channel signal", app_matrix },
    { "about", "About this operating system", app_about },
    { 0, 0, 0 }
};

const struct program *program_find(const char *name)
{
    unsigned int i;
    for (i = 0; programs[i].name; ++i) {
        const char *left = name;
        const char *right = programs[i].name;
        while (*left && *right && *left == *right) {
            ++left;
            ++right;
        }
        if (*left == 0 && *right == 0) return &programs[i];
    }
    return 0;
}

void program_list(void)
{
    unsigned int i;
    for (i = 0; programs[i].name; ++i) {
        console_write("  ", 0x07);
        console_write(programs[i].name, 0x0b);
        console_write("  -  ", 0x08);
        console_write_line(programs[i].description, 0x07);
    }
}
