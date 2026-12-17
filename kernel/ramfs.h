#ifndef NEON_RAMFS_H
#define NEON_RAMFS_H

typedef unsigned char ramfs_u8;
typedef unsigned int ramfs_u32;

#define RAMFS_MAX_FILES 16
#define RAMFS_PATH_MAX 64
#define RAMFS_FILE_MAX 2048

struct ramfs_file {
    char path[RAMFS_PATH_MAX];
    ramfs_u32 size;
    ramfs_u8 data[RAMFS_FILE_MAX];
    int used;
};

enum {
    RAMFS_OK = 0,
    RAMFS_ERR_PATH = -1,
    RAMFS_ERR_SIZE = -2,
    RAMFS_ERR_FULL = -3
};

void ramfs_init(void);
const struct ramfs_file *ramfs_find(const char *path);
const struct ramfs_file *ramfs_file_at(ramfs_u32 index);
int ramfs_write(const char *path, const ramfs_u8 *data, ramfs_u32 size);
int ramfs_remove(const char *path);

#endif
