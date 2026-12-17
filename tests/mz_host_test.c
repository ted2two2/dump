#include "mz.h"

#include <stdio.h>

static char output[128];
static unsigned int output_length;

static void put16(mz_u8 *image, unsigned int offset, unsigned int value)
{
    image[offset] = (mz_u8)value;
    image[offset + 1] = (mz_u8)(value >> 8);
}

void console_write_n(const char *text, mz_u32 length, unsigned char color)
{
    (void)color;
    while (length-- && output_length < sizeof(output) - 1)
        output[output_length++] = *text++;
    output[output_length] = 0;
}

static unsigned int make_image(mz_u8 *image, const mz_u8 *code, unsigned int code_size)
{
    unsigned int size = 32 + code_size;
    unsigned int i;
    for (i = 0; i < size; ++i) image[i] = 0;
    put16(image, 0, 0x5a4d);
    put16(image, 2, size);
    put16(image, 4, 1);
    put16(image, 6, 1);
    put16(image, 8, 2);
    put16(image, 10, 0x1000);
    put16(image, 12, 0xffff);
    put16(image, 16, 0xfffe);
    put16(image, 24, 28);
    put16(image, 28, 1);
    put16(image, 30, 0);
    for (i = 0; i < code_size; ++i) image[32 + i] = code[i];
    return size;
}

int main(void)
{
    mz_u8 image[256];
    int exit_code = -1;
    unsigned int size;
    static const mz_u8 exit_program[] = {
        0xb8, 0x00, 0x00, 0x8e, 0xd8,
        0xb8, 0x00, 0x4c, 0xcd, 0x21
    };
    static const mz_u8 unsupported_program[] = { 0x0f };
    static const mz_u8 control_program[] = {
        0xfa, 0xfb, 0x9c, 0x5b, 0x53, 0x9d, 0x9c, 0x58,
        0x25, 0x00, 0x02, 0x3d, 0x00, 0x02, 0x75, 0x04,
        0xf4, 0xb8, 0x01, 0x4c, 0xcd, 0x21
    };
    static const mz_u8 flags_program[] = {
        0xf9, 0x73, 0x07, 0xf8, 0x72, 0x04, 0xf4,
        0xb8, 0x01, 0x4c, 0xcd, 0x21
    };
    static const mz_u8 loop_stack_program[] = {
        0xb9, 0x03, 0x00, 0xb8, 0x00, 0x00, 0x40, 0xe2, 0xfd,
        0x3d, 0x03, 0x00, 0x75, 0x04, 0xb8, 0x00, 0x4c, 0xcd, 0x21
    };
    static const mz_u8 arithmetic_program[] = {
        0xb8, 0x01, 0x80, 0xc1, 0xf8, 0x01, 0x3d, 0x00, 0xc0,
        0x75, 0x09, 0xc1, 0xe0, 0x01, 0x3d, 0x00, 0x80, 0x75, 0x01,
        0xf4, 0xb8, 0x01, 0x4c, 0xcd, 0x21
    };
    static const mz_u8 pusha_program[] = {
        0xb8, 0x34, 0x12, 0xb9, 0x78, 0x56, 0x60, 0x31, 0xc0, 0x31, 0xc9,
        0x61, 0x3d, 0x34, 0x12, 0x75, 0x06, 0x81, 0xf9, 0x78, 0x56,
        0x75, 0x01, 0xf4, 0xb8, 0x01, 0x4c, 0xcd, 0x21
    };
    static const mz_u8 string_program[0x40 + 12] = {
        0x0e, 0x07, 0x8c, 0xc8, 0x8e, 0xd8,
        0xbe, 0x40, 0x00, 0xb9, 0x0c, 0x00, 0xbf, 0x00, 0x01,
        0xf3, 0xa4, 0xba, 0x00, 0x01, 0xb4, 0x09, 0xcd, 0x21,
        0xb8, 0x00, 0x4c, 0xcd, 0x21,
        [0x40] = 'I', 'N', 'S', 'T', 'R', 'U', 'C', 'T', 'I', 'O', 'N', '$'
    };

    size = make_image(image, exit_program, sizeof(exit_program));
    if (!mz_is_executable(image, size) || mz_run(image, size, &exit_code) != MZ_OK || exit_code != 0) {
        fputs("valid MZ image with relocation did not exit cleanly\n", stderr);
        return 1;
    }

    put16(image, 28, 0xffff);
    if (mz_run(image, size, &exit_code) != MZ_ERR_FORMAT) {
        fputs("invalid relocation was not rejected\n", stderr);
        return 1;
    }

    size = make_image(image, unsupported_program, sizeof(unsupported_program));
    put16(image, 6, 0);
    if (mz_run(image, size, &exit_code) != MZ_ERR_INSTRUCTION) {
        fputs("unsupported instruction was not reported\n", stderr);
        return 1;
    }

    size = make_image(image, exit_program, sizeof(exit_program));
    put16(image, 6, 0);
    put16(image, 10, 0xffff);
    if (mz_run(image, size, &exit_code) != MZ_ERR_MEMORY) {
        fputs("excessive DOS memory request was not rejected\n", stderr);
        return 1;
    }

    size = make_image(image, control_program, sizeof(control_program));
    put16(image, 6, 0);
    if (mz_run(image, size, &exit_code) != MZ_OK || exit_code != 0) {
        fputs("CLI/STI/HLT or PUSHF/POPF did not work\n", stderr);
        return 1;
    }

    size = make_image(image, flags_program, sizeof(flags_program));
    put16(image, 6, 0);
    if (mz_run(image, size, &exit_code) != MZ_OK || exit_code != 0) {
        fputs("CLC/STC or conditional branches failed\n", stderr);
        return 1;
    }

    size = make_image(image, loop_stack_program, sizeof(loop_stack_program));
    put16(image, 6, 0);
    if (mz_run(image, size, &exit_code) != MZ_OK || exit_code != 0) {
        fputs("LOOP, INC, CMP, or conditional branch instructions failed\n", stderr);
        return 1;
    }

    size = make_image(image, arithmetic_program, sizeof(arithmetic_program));
    put16(image, 6, 0);
    if (mz_run(image, size, &exit_code) != MZ_OK || exit_code != 0) {
        fputs("SAR, SHL, or immediate arithmetic instructions failed\n", stderr);
        return 1;
    }

    size = make_image(image, pusha_program, sizeof(pusha_program));
    put16(image, 6, 0);
    if (mz_run(image, size, &exit_code) != MZ_OK || exit_code != 0) {
        fputs("PUSHA/POPA or register preservation failed\n", stderr);
        return 1;
    }

    size = make_image(image, string_program, sizeof(string_program));
    put16(image, 6, 0);
    output_length = 0;
    output[0] = 0;
    if (mz_run(image, size, &exit_code) != MZ_OK || exit_code != 0 ||
        output_length != 11 || output[0] != 'I' || output[10] != 'N') {
        fputs("REP MOVSB or DOS string output failed\n", stderr);
        return 1;
    }

    puts("MZ parser, relocation, DOS services, control/flag/arithmetic/loop/stack/string instructions passed");
    return 0;
}
