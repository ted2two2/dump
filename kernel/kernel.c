#include "programs.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define VGA_MEMORY ((volatile u16 *)0xb8000)
#define WIDTH 80
#define HEIGHT 25
#define CONTENT_TOP 4
#define CONTENT_BOTTOM 22
#define COLOR_DEFAULT 0x07
#define COLOR_CYAN 0x0b
#define COLOR_LIME 0x0a
#define COLOR_PINK 0x0d
#define COLOR_RED 0x0c

static u32 cursor_x;
static u32 cursor_y = CONTENT_TOP;
static char command_buffer[128];
static u32 command_length;

static inline u8 inb(u16 port)
{
    u8 value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void outb(u16 port, u8 value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static void put_cell(u32 x, u32 y, char character, u8 color)
{
    if (x < WIDTH && y < HEIGHT)
        VGA_MEMORY[y * WIDTH + x] = (u16)character | ((u16)color << 8);
}

static void set_cursor(void)
{
    u16 position = (u16)(cursor_y * WIDTH + cursor_x);
    outb(0x3d4, 0x0f);
    outb(0x3d5, (u8)(position & 0xff));
    outb(0x3d4, 0x0e);
    outb(0x3d5, (u8)(position >> 8));
}

static void scroll_content(void)
{
    u32 row;
    u32 column;
    for (row = CONTENT_TOP; row < CONTENT_BOTTOM; ++row)
        for (column = 0; column < WIDTH; ++column)
            VGA_MEMORY[row * WIDTH + column] = VGA_MEMORY[(row + 1) * WIDTH + column];
    for (column = 0; column < WIDTH; ++column)
        put_cell(column, CONTENT_BOTTOM, ' ', COLOR_DEFAULT);
    cursor_y = CONTENT_BOTTOM;
}

static void console_newline(void)
{
    cursor_x = 0;
    ++cursor_y;
    if (cursor_y > CONTENT_BOTTOM) scroll_content();
    set_cursor();
}

void console_write(const char *text, u8 color)
{
    while (*text) {
        if (*text == '\n') {
            console_newline();
            ++text;
        } else {
            put_cell(cursor_x, cursor_y, *text++, color);
            if (++cursor_x >= WIDTH) console_newline();
        }
    }
    set_cursor();
}

void console_write_line(const char *text, u8 color)
{
    console_write(text, color);
    console_newline();
}

static void draw_frame(void)
{
    u32 x;
    for (x = 0; x < WIDTH * HEIGHT; ++x) VGA_MEMORY[x] = (u16)' ' | ((u16)COLOR_DEFAULT << 8);
    for (x = 0; x < WIDTH; ++x) {
        put_cell(x, 0, x == 0 || x == WIDTH - 1 ? '+' : '-', COLOR_CYAN);
        put_cell(x, 2, x == 0 || x == WIDTH - 1 ? '+' : '-', COLOR_PINK);
        put_cell(x, 3, x == 0 || x == WIDTH - 1 ? '|' : ' ', COLOR_CYAN);
        put_cell(x, 23, x == 0 || x == WIDTH - 1 ? '+' : '-', COLOR_CYAN);
    }
    put_cell(2, 1, 'N', COLOR_CYAN);
    put_cell(3, 1, 'E', COLOR_CYAN);
    put_cell(4, 1, 'O', COLOR_PINK);
    put_cell(5, 1, 'N', COLOR_PINK);
    put_cell(7, 1, '/', COLOR_DEFAULT);
    put_cell(8, 1, '/', COLOR_DEFAULT);
    put_cell(9, 1, 'X', COLOR_CYAN);
    put_cell(10, 1, '8', COLOR_CYAN);
    put_cell(11, 1, '6', COLOR_CYAN);
    put_cell(51, 1, 'X', COLOR_LIME);
    put_cell(52, 1, '8', COLOR_LIME);
    put_cell(53, 1, '6', COLOR_LIME);
    put_cell(54, 1, ' ', COLOR_DEFAULT);
    put_cell(55, 1, 'P', COLOR_DEFAULT);
    put_cell(56, 1, 'R', COLOR_DEFAULT);
    put_cell(57, 1, 'O', COLOR_DEFAULT);
    put_cell(58, 1, 'T', COLOR_DEFAULT);
    put_cell(59, 1, 'E', COLOR_DEFAULT);
    put_cell(60, 1, 'C', COLOR_DEFAULT);
    put_cell(61, 1, 'T', COLOR_DEFAULT);
    put_cell(62, 1, 'E', COLOR_DEFAULT);
    put_cell(63, 1, 'D', COLOR_DEFAULT);
    put_cell(65, 1, 'M', COLOR_LIME);
    put_cell(66, 1, 'O', COLOR_LIME);
    put_cell(67, 1, 'D', COLOR_LIME);
    put_cell(68, 1, 'E', COLOR_LIME);
    cursor_x = 1;
    cursor_y = CONTENT_TOP;
    set_cursor();
}

static void prompt(void)
{
    console_write("neon", COLOR_CYAN);
    console_write(">", COLOR_PINK);
    console_write(" ", COLOR_DEFAULT);
}

static int text_equal(const char *left, const char *right)
{
    while (*left && *right && *left == *right) {
        ++left;
        ++right;
    }
    return *left == 0 && *right == 0;
}

static char *skip_spaces(char *text)
{
    while (*text == ' ' || *text == '\t') ++text;
    return text;
}

static void command_help(void)
{
    console_write_line("AVAILABLE COMMANDS", COLOR_CYAN);
    console_write_line("  help             Show this command list", COLOR_DEFAULT);
    console_write_line("  ls [path]        List virtual files and programs", COLOR_DEFAULT);
    console_write_line("  run <program>    Launch a program from /bin", COLOR_DEFAULT);
    console_write_line("  neofetch         Show system identity", COLOR_DEFAULT);
    console_write_line("  matrix           Print a secure-channel signal", COLOR_DEFAULT);
    console_write_line("  about            About this operating system", COLOR_DEFAULT);
    console_write_line("  sysinfo          Show processor and system details", COLOR_DEFAULT);
    console_write_line("  echo <text>      Print text", COLOR_DEFAULT);
    console_write_line("  clear            Clear the console", COLOR_DEFAULT);
    console_write_line("  reboot           Reboot the machine", COLOR_DEFAULT);
}

static void command_ls(char *argument)
{
    if (*argument && !text_equal(argument, "/") && !text_equal(argument, "/bin") &&
        !text_equal(argument, "bin") && !text_equal(argument, ".") &&
        !text_equal(argument, "/home/guest")) {
        console_write("ls: ", COLOR_RED);
        console_write(argument, COLOR_RED);
        console_write_line(": no such directory", COLOR_RED);
        return;
    }
    if (text_equal(argument, "/bin") || text_equal(argument, "bin")) {
        console_write_line("Programs in /bin:", COLOR_CYAN);
        program_list();
        return;
    }
    console_write_line("bin/     dev/     etc/     home/guest/     tmp/", COLOR_CYAN);
    console_write_line("Use 'ls /bin' to list executable programs.", COLOR_DEFAULT);
}

static void execute_program(const char *name)
{
    const struct program *program = program_find(name);
    if (!program) {
        console_write("neon: ", COLOR_RED);
        console_write(name, COLOR_RED);
        console_write_line(": executable not found (try 'ls /bin')", COLOR_RED);
        return;
    }
    program->main();
}

static void run_command(char *line)
{
    char *command = skip_spaces(line);
    char *argument = command;
    while (*argument && *argument != ' ' && *argument != '\t') ++argument;
    if (*argument) *argument++ = 0;
    argument = skip_spaces(argument);

    if (!*command) return;
    if (text_equal(command, "help")) command_help();
    else if (text_equal(command, "ls")) command_ls(argument);
    else if (text_equal(command, "run")) {
        if (!*argument) console_write_line("Usage: run <program>", COLOR_PINK);
        else execute_program(argument);
    } else if (text_equal(command, "neofetch") || text_equal(command, "matrix") || text_equal(command, "about")) {
        execute_program(command);
    } else if (text_equal(command, "sysinfo")) {
        console_write_line("Architecture: x86 (32-bit protected mode)", COLOR_CYAN);
        console_write_line("Boot:        BIOS floppy image", COLOR_DEFAULT);
        console_write_line("Display:     VGA text mode 80x25", COLOR_DEFAULT);
        console_write_line("Input:       PS/2 keyboard, polling", COLOR_DEFAULT);
        console_write_line("Programs:    statically linked in-memory /bin", COLOR_DEFAULT);
    } else if (text_equal(command, "echo")) {
        console_write_line(argument, COLOR_LIME);
    } else if (text_equal(command, "clear")) {
        draw_frame();
    } else if (text_equal(command, "reboot")) {
        console_write_line("Rebooting...", COLOR_PINK);
        __asm__ volatile ("cli");
        while (inb(0x64) & 2) { }
        outb(0x64, 0xfe);
        for (;;) __asm__ volatile ("hlt");
    } else {
        console_write("neon: command not found: ", COLOR_RED);
        console_write_line(command, COLOR_RED);
        console_write_line("Type 'help' to see available commands.", COLOR_DEFAULT);
    }
}

static const char keymap[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5',
    [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0a] = '9', [0x0b] = '0',
    [0x0c] = '-', [0x0d] = '=', [0x0e] = '\b', [0x0f] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1a] = '[', [0x1b] = ']', [0x1c] = '\n', [0x1e] = 'a', [0x1f] = 's',
    [0x20] = 'd', [0x21] = 'f', [0x22] = 'g', [0x23] = 'h', [0x24] = 'j',
    [0x25] = 'k', [0x26] = 'l', [0x27] = ';', [0x28] = '\'', [0x29] = '`',
    [0x2b] = '\\', [0x2c] = 'z', [0x2d] = 'x', [0x2e] = 'c', [0x2f] = 'v',
    [0x30] = 'b', [0x31] = 'n', [0x32] = 'm', [0x33] = ',', [0x34] = '.',
    [0x35] = '/', [0x37] = '*', [0x39] = ' '
};

static char shifted_key(char key)
{
    if (key >= 'a' && key <= 'z') return (char)(key - 'a' + 'A');
    switch (key) {
        case '1': return '!'; case '2': return '@'; case '3': return '#';
        case '4': return '$'; case '5': return '%'; case '6': return '^';
        case '7': return '&'; case '8': return '*'; case '9': return '(';
        case '0': return ')'; case '-': return '_'; case '=': return '+';
        case '[': return '{'; case ']': return '}'; case ';': return ':';
        case '\'': return '"'; case '`': return '~'; case '\\': return '|';
        case ',': return '<'; case '.': return '>'; case '/': return '?';
        default: return key;
    }
}

static void keyboard_loop(void)
{
    int shift = 0;
    for (;;) {
        u8 scan;
        char key;
        if (!(inb(0x64) & 1)) {
            __asm__ volatile ("pause");
            continue;
        }
        scan = inb(0x60);
        if (scan == 0x2a || scan == 0x36) { shift = 1; continue; }
        if (scan == 0xaa || scan == 0xb6) { shift = 0; continue; }
        if (scan & 0x80) continue;
        key = keymap[scan];
        if (!key) continue;
        if (shift) key = shifted_key(key);
        if (key == '\t') continue;
        if (key == '\b') {
            if (command_length) {
                --command_length;
                if (cursor_x) --cursor_x;
                else if (cursor_y > CONTENT_TOP) { --cursor_y; cursor_x = WIDTH - 1; }
                put_cell(cursor_x, cursor_y, ' ', COLOR_DEFAULT);
                set_cursor();
            }
            continue;
        }
        if (key == '\n') {
            console_newline();
            command_buffer[command_length] = 0;
            run_command(command_buffer);
            command_length = 0;
            prompt();
            continue;
        }
        if (command_length < sizeof(command_buffer) - 1) {
            command_buffer[command_length++] = key;
            console_write(&key, COLOR_DEFAULT);
        }
    }
}

void kernel_main(void)
{
    draw_frame();
    console_write_line("  Welcome to NEON//X86.", COLOR_LIME);
    console_write_line("  A real x86 machine, running a small neon OS.", COLOR_DEFAULT);
    console_write_line("  Type 'help' to get started. Try 'run neofetch'.", COLOR_DEFAULT);
    console_newline();
    prompt();
    keyboard_loop();
}
