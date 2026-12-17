#ifndef NEON_MZ_H
#define NEON_MZ_H

typedef unsigned char mz_u8;
typedef unsigned int mz_u32;

enum {
    MZ_OK = 0,
    MZ_ERR_FORMAT = -1,
    MZ_ERR_MEMORY = -2,
    MZ_ERR_INSTRUCTION = -3,
    MZ_ERR_LIMIT = -4
};

int mz_is_executable(const mz_u8 *image, mz_u32 size);
int mz_run(const mz_u8 *image, mz_u32 size, int *exit_code);

#endif
