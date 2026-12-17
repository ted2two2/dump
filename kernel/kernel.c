#include "ramfs.h"
#include "syscall.h"
#include "mz.h"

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
#define COLOR_BLUE 0x09
#define COLOR_YELLOW 0x0e
#define COLOR_GRAY 0x08

static u32 cursor_x;
static u32 cursor_y = CONTENT_TOP;
static char command_buffer[128];
static u32 command_length;
static u8 prompt_color = COLOR_CYAN;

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

void console_write_n(const char *text, u32 length, u8 color)
{
    u32 i;
    for (i = 0; i < length; ++i) {
        if (text[i] == '\n') {
            console_newline();
        } else if (text[i] == '\r') {
            continue;
        } else if (text[i] >= 0x20 && text[i] <= 0x7e) {
            put_cell(cursor_x, cursor_y, text[i], color);
            if (++cursor_x >= WIDTH) console_newline();
        } else {
            put_cell(cursor_x, cursor_y, '.', color);
            if (++cursor_x >= WIDTH) console_newline();
        }
    }
    set_cursor();
}

void console_write(const char *text, u8 color)
{
    u32 length = 0;
    while (text[length]) ++length;
    console_write_n(text, length, color);
}

void console_write_line(const char *text, u8 color)
{
    console_write(text, color);
    console_newline();
}

void console_clear(void)
{
    u32 x;
    u32 y;
    for (y = CONTENT_TOP; y <= CONTENT_BOTTOM; ++y)
        for (x = 0; x < WIDTH; ++x)
            put_cell(x, y, ' ', COLOR_DEFAULT);
    cursor_x = 1;
    cursor_y = CONTENT_TOP;
    set_cursor();
}

static void draw_frame(void)
{
    u32 x;
    for (x = 0; x < WIDTH * HEIGHT; ++x) VGA_MEMORY[x] = (u16)' ' | ((u16)COLOR_DEFAULT << 8);
    for (x = 0; x < WIDTH; ++x) {
        static const u8 neon_colors[] = { COLOR_CYAN, COLOR_BLUE, COLOR_PINK, COLOR_YELLOW, COLOR_LIME };
        put_cell(x, 0, x == 0 || x == WIDTH - 1 ? '+' : '-', neon_colors[x % (sizeof(neon_colors) / sizeof(neon_colors[0]))]);
        put_cell(x, 2, x == 0 || x == WIDTH - 1 ? '+' : '-', neon_colors[(x + 2) % (sizeof(neon_colors) / sizeof(neon_colors[0]))]);
        put_cell(x, 3, x == 0 || x == WIDTH - 1 ? '|' : ' ', COLOR_CYAN);
        put_cell(x, 23, x == 0 || x == WIDTH - 1 ? '+' : '-', neon_colors[(x + 3) % (sizeof(neon_colors) / sizeof(neon_colors[0]))]);
        put_cell(x, 24, ' ', COLOR_DEFAULT);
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
    put_cell(2, 24, 'R', COLOR_CYAN);
    put_cell(3, 24, 'A', COLOR_CYAN);
    put_cell(4, 24, 'M', COLOR_CYAN);
    put_cell(5, 24, 'F', COLOR_CYAN);
    put_cell(6, 24, 'S', COLOR_CYAN);
    put_cell(7, 24, ':', COLOR_GRAY);
    put_cell(9, 24, 'O', COLOR_LIME);
    put_cell(10, 24, 'N', COLOR_LIME);
    put_cell(11, 24, 'L', COLOR_LIME);
    put_cell(12, 24, 'I', COLOR_LIME);
    put_cell(13, 24, 'N', COLOR_LIME);
    put_cell(14, 24, 'E', COLOR_LIME);
    put_cell(18, 24, '|', COLOR_GRAY);
    put_cell(20, 24, 'S', COLOR_PINK);
    put_cell(21, 24, 'Y', COLOR_PINK);
    put_cell(22, 24, 'S', COLOR_PINK);
    put_cell(23, 24, ':', COLOR_GRAY);
    put_cell(25, 24, 'I', COLOR_YELLOW);
    put_cell(26, 24, 'N', COLOR_YELLOW);
    put_cell(27, 24, 'T', COLOR_YELLOW);
    put_cell(29, 24, '8', COLOR_YELLOW);
    put_cell(30, 24, '0', COLOR_YELLOW);
    put_cell(31, 24, ' ', COLOR_YELLOW);
    put_cell(32, 24, '|', COLOR_GRAY);
    put_cell(34, 24, '1', COLOR_BLUE);
    put_cell(35, 24, '6', COLOR_BLUE);
    put_cell(37, 24, 'C', COLOR_BLUE);
    put_cell(38, 24, 'O', COLOR_BLUE);
    put_cell(39, 24, 'L', COLOR_BLUE);
    put_cell(40, 24, 'O', COLOR_BLUE);
    put_cell(41, 24, 'R', COLOR_BLUE);
    put_cell(42, 24, 'S', COLOR_BLUE);
    cursor_x = 1;
    cursor_y = CONTENT_TOP;
    set_cursor();
}

static void prompt(void)
{
    console_write("neon", prompt_color);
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
    console_write_line("  ls [path]        List RAM filesystem files", COLOR_DEFAULT);
    console_write_line("  cat <path>       Read a file", COLOR_DEFAULT);
    console_write_line("  write <path> ... Create or replace a file", COLOR_DEFAULT);
    console_write_line("  rm <path>        Remove a file from RAMFS", COLOR_DEFAULT);
    console_write_line("  run <program>    Run a flat binary or DOS MZ executable", COLOR_DEFAULT);
    console_write_line("                 DOS: 8086 subset + INT 20h / INT 21h", COLOR_GRAY);
    console_write_line("  colors           Show the 16-color VGA palette", COLOR_DEFAULT);
    console_write_line("  color <name>     Change the shell prompt color", COLOR_DEFAULT);
    console_write_line("  sysinfo          Show processor and system details", COLOR_DEFAULT);
    console_write_line("  echo <text>      Print text", COLOR_DEFAULT);
    console_write_line("  clear            Clear the console", COLOR_DEFAULT);
    console_write_line("  reboot           Reboot the machine", COLOR_DEFAULT);
}

static int path_has_prefix(const char *path, const char *prefix)
{
    while (*prefix) {
        if (*path++ != *prefix++) return 0;
    }
    return 1;
}

static u32 text_length(const char *text)
{
    u32 length = 0;
    while (text[length]) ++length;
    return length;
}

static void command_ls(char *argument)
{
    u32 index = 0;
    u32 count = 0;
    char prefix[RAMFS_PATH_MAX];
    u32 length;
    if (!*argument || text_equal(argument, "/") || text_equal(argument, ".")) {
        prefix[0] = 0;
    } else {
        length = text_length(argument);
        if (length >= sizeof(prefix)) {
            console_write_line("ls: path too long", COLOR_RED);
            return;
        }
        while (length && argument[length - 1] == '/') argument[--length] = 0;
        for (index = 0; index <= length; ++index) prefix[index] = argument[index];
        if (!text_equal(prefix, "/bin") && !text_equal(prefix, "/tmp") &&
            !text_equal(prefix, "/etc") && !text_equal(prefix, "/home")) {
            console_write("ls: ", COLOR_RED);
            console_write(argument, COLOR_RED);
            console_write_line(": no such directory", COLOR_RED);
            return;
        }
        if (length > 1) prefix[length++] = '/';
        prefix[length] = 0;
    }
    console_write_line("NAME                             SIZE  TYPE", COLOR_YELLOW);
    for (index = 0; index < RAMFS_MAX_FILES; ++index) {
        const struct ramfs_file *file = ramfs_file_at(index);
        u32 i;
        if (!file) break;
        if (prefix[0] && !path_has_prefix(file->path, prefix)) continue;
        if (prefix[0]) {
            const char *rest = file->path + text_length(prefix);
            if (!*rest || rest[0] == '/') continue;
            console_write("  ", COLOR_DEFAULT);
            console_write(rest, COLOR_CYAN);
        } else {
            console_write("  ", COLOR_DEFAULT);
            console_write(file->path, path_has_prefix(file->path, "/bin/") ? COLOR_PINK : COLOR_CYAN);
        }
        for (i = 0; i < 32; ++i) {
            const char *name = prefix[0] ? file->path + text_length(prefix) : file->path;
            if (!name[i]) break;
        }
        while (i++ < 34) console_write(" ", COLOR_DEFAULT);
        if (file->size >= 1000) {
            char digits[4];
            digits[0] = (char)('0' + file->size / 1000);
            digits[1] = (char)('0' + (file->size / 100) % 10);
            digits[2] = (char)('0' + (file->size / 10) % 10);
            digits[3] = 0;
            console_write(digits, COLOR_YELLOW);
        } else if (file->size >= 100) {
            char digits[4];
            digits[0] = (char)('0' + file->size / 100);
            digits[1] = (char)('0' + (file->size / 10) % 10);
            digits[2] = (char)('0' + file->size % 10);
            digits[3] = 0;
            console_write(digits, COLOR_YELLOW);
        } else if (file->size >= 10) {
            char digits[3];
            digits[0] = (char)('0' + file->size / 10);
            digits[1] = (char)('0' + file->size % 10);
            digits[2] = 0;
            console_write(digits, COLOR_YELLOW);
        } else {
            char digits[2] = { (char)('0' + file->size), 0 };
            console_write(digits, COLOR_YELLOW);
        }
        console_write(path_has_prefix(file->path, "/bin/") ? "  EXEC\n" : "  FILE\n",
                      path_has_prefix(file->path, "/bin/") ? COLOR_LIME : COLOR_GRAY);
        ++count;
    }
    if (!count) console_write_line("  (empty)", COLOR_GRAY);
}

static int make_program_path(const char *name, char *path)
{
    u32 i = 0;
    const char *source = name;
    if (name[0] != '/') {
        const char prefix[] = "/bin/";
        for (i = 0; i < sizeof(prefix) - 1; ++i) path[i] = prefix[i];
    }
    while (*source && i < RAMFS_PATH_MAX - 1) path[i++] = *source++;
    path[i] = 0;
    return *source == 0;
}

static void execute_program(const char *name)
{
    char path[RAMFS_PATH_MAX];
    const struct ramfs_file *file;
    if (!make_program_path(name, path) || !(file = ramfs_find(path))) {
        console_write("neon: ", COLOR_RED);
        console_write(name, COLOR_RED);
        console_write_line(": executable not found (try 'ls /bin')", COLOR_RED);
        return;
    }
    syscall_run(file->data, file->size);
    if (syscall_last_exit_status() == MZ_ERR_FORMAT)
        console_write_line("MZ: invalid or malformed executable", COLOR_RED);
    else if (syscall_last_exit_status() == MZ_ERR_MEMORY)
        console_write_line("MZ: executable exceeds available DOS memory", COLOR_RED);
    else if (syscall_last_exit_status() == MZ_ERR_INSTRUCTION)
        console_write_line("MZ: unsupported instruction or DOS interrupt", COLOR_RED);
    else if (syscall_last_exit_status() == MZ_ERR_LIMIT)
        console_write_line("MZ: instruction budget exhausted", COLOR_RED);
    else if (syscall_last_exit_status())
        console_write_line("program exited with a non-zero status", COLOR_RED);
}

static void command_cat(char *path)
{
    const struct ramfs_file *file = ramfs_find(path);
    if (!file) {
        console_write("cat: ", COLOR_RED);
        console_write(path, COLOR_RED);
        console_write_line(": file not found", COLOR_RED);
        return;
    }
    console_write_n((const char *)file->data, file->size, COLOR_DEFAULT);
    if (!file->size || file->data[file->size - 1] != '\n') console_newline();
}

static char *split_argument(char *text)
{
    while (*text && *text != ' ' && *text != '\t') ++text;
    if (*text) *text++ = 0;
    return skip_spaces(text);
}

static void command_write(char *arguments)
{
    char *path = arguments;
    char *data = split_argument(arguments);
    u32 size = text_length(data);
    int result = ramfs_write(path, (const u8 *)data, size);
    if (result == RAMFS_ERR_PATH) console_write_line("write: invalid path (use an absolute path)", COLOR_RED);
    else if (result == RAMFS_ERR_SIZE) console_write_line("write: file is too large", COLOR_RED);
    else if (result == RAMFS_ERR_FULL) console_write_line("write: RAM filesystem is full", COLOR_RED);
    else console_write_line("saved in RAMFS", COLOR_LIME);
}

static void command_colors(void)
{
    static const char *names[] = {
        "black", "blue", "green", "cyan", "red", "magenta", "brown", "light gray",
        "dark gray", "bright blue", "bright green", "bright cyan", "bright red",
        "bright magenta", "yellow", "white"
    };
    u32 i;
    for (i = 1; i < 16; ++i) {
        console_write("  ", COLOR_DEFAULT);
        console_write(names[i], (u8)i);
        console_write_line("  NEON//X86", (u8)i);
    }
}

static void command_color(char *name)
{
    static const char *names[] = {
        "black", "blue", "green", "cyan", "red", "magenta", "brown", "lightgray",
        "darkgray", "brightblue", "brightgreen", "brightcyan", "brightred",
        "brightmagenta", "yellow", "white"
    };
    u32 i;
    for (i = 1; i < 16; ++i) {
        if (text_equal(name, names[i])) {
            prompt_color = (u8)i;
            console_write("prompt color: ", COLOR_GRAY);
            console_write_line(names[i], prompt_color);
            return;
        }
    }
    console_write_line("color: use 'colors' to list available names", COLOR_RED);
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
    }
    else if (text_equal(command, "cat")) command_cat(argument);
    else if (text_equal(command, "write")) command_write(argument);
    else if (text_equal(command, "rm")) {
        if (ramfs_remove(argument) == RAMFS_OK) console_write_line("removed from RAMFS", COLOR_LIME);
        else console_write_line("rm: file not found", COLOR_RED);
    } else if (text_equal(command, "colors")) command_colors();
    else if (text_equal(command, "color")) command_color(argument);
    else if (text_equal(command, "sysinfo")) {
        console_write_line("Architecture: x86 (32-bit protected mode)", COLOR_CYAN);
        console_write_line("Boot:        BIOS floppy image", COLOR_DEFAULT);
        console_write_line("Display:     VGA text mode 80x25", COLOR_DEFAULT);
        console_write_line("Input:       PS/2 keyboard, polling", COLOR_DEFAULT);
        console_write_line("RAMFS:       16 volatile files, 2048 bytes each", COLOR_LIME);
        console_write_line("Syscalls:    int 0x80 (write, exit, calls, clear)", COLOR_PINK);
        console_write_line("Execution:   flat binaries + interpreted 16-bit DOS MZ", COLOR_YELLOW);
    } else if (text_equal(command, "echo")) {
        console_write_line(argument, COLOR_LIME);
    } else if (text_equal(command, "clear")) {
        console_clear();
    } else if (text_equal(command, "reboot")) {
        console_write_line("Rebooting...", COLOR_PINK);
        __asm__ volatile ("cli");
        while (inb(0x64) & 2) { }
        outb(0x64, 0xfe);
        for (;;) __asm__ volatile ("hlt");
    } else {
        if (ramfs_find(command)) {
            execute_program(command);
            return;
        }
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
    ramfs_init();
    syscall_init();
    console_write_line("  Welcome to NEON//X86.", COLOR_LIME);
    console_write_line("  BIOS boot | 32-bit protected mode | VGA neon palette", COLOR_CYAN);
    console_write_line("  RAMFS mounted at / | flat x86 binaries in /bin", COLOR_PINK);
    console_write_line("  Type 'help' to get started. Try 'run hello.exe'.", COLOR_YELLOW);
    console_newline();
    prompt();
    keyboard_loop();
}
