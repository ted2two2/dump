#include "mz.h"

#include <stdio.h>

static void put16(mz_u8 *image, unsigned int offset, unsigned int value)
{
    image[offset] = (mz_u8)value;
    image[offset + 1] = (mz_u8)(value >> 8);
}

void console_write_n(const char *text, mz_u32 length, unsigned char color)
{
    (void)text;
    (void)length;
    (void)color;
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
    mz_u8 image[64];
    int exit_code = -1;
    unsigned int size;
    static const mz_u8 exit_program[] = {
        0xb8, 0x00, 0x00, 0x8e, 0xd8,
        0xb8, 0x00, 0x4c, 0xcd, 0x21
    };
    static const mz_u8 unsupported_program[] = { 0x0f };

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

    puts("MZ parser, relocation, DOS exit, and invalid-image tests passed");
    return 0;
}
