#include "ramfs.h"
#include "ramfs_images.h"

static struct ramfs_file files[RAMFS_MAX_FILES];

static ramfs_u32 string_length(const char *text)
{
    ramfs_u32 length = 0;
    while (text[length]) ++length;
    return length;
}

static int string_equal(const char *left, const char *right)
{
    while (*left && *right && *left == *right) {
        ++left;
        ++right;
    }
    return *left == 0 && *right == 0;
}

static int valid_path(const char *path)
{
    ramfs_u32 i;
    ramfs_u32 length;
    if (!path || path[0] != '/') return 0;
    length = string_length(path);
    if (length < 2 || length >= RAMFS_PATH_MAX) return 0;
    for (i = 0; i + 1 < length; ++i)
        if (path[i] == '.' && path[i + 1] == '.') return 0;
    return 1;
}

const struct ramfs_file *ramfs_find(const char *path)
{
    ramfs_u32 i;
    if (!path) return 0;
    for (i = 0; i < RAMFS_MAX_FILES; ++i)
        if (files[i].used && string_equal(files[i].path, path)) return &files[i];
    return 0;
}

const struct ramfs_file *ramfs_file_at(ramfs_u32 index)
{
    ramfs_u32 i;
    for (i = 0; i < RAMFS_MAX_FILES; ++i) {
        if (!files[i].used) continue;
        if (index == 0) return &files[i];
        --index;
    }
    return 0;
}

int ramfs_write(const char *path, const ramfs_u8 *data, ramfs_u32 size)
{
    ramfs_u32 i;
    struct ramfs_file *file = 0;
    if (!valid_path(path)) return RAMFS_ERR_PATH;
    if (size > RAMFS_FILE_MAX || (size && !data)) return RAMFS_ERR_SIZE;
    for (i = 0; i < RAMFS_MAX_FILES; ++i) {
        if (files[i].used && string_equal(files[i].path, path)) {
            file = &files[i];
            break;
        }
        if (!files[i].used && !file) file = &files[i];
    }
    if (!file) return RAMFS_ERR_FULL;
    for (i = 0; i < RAMFS_PATH_MAX; ++i) file->path[i] = 0;
    for (i = 0; path[i]; ++i) file->path[i] = path[i];
    for (i = 0; i < size; ++i) file->data[i] = data[i];
    file->size = size;
    file->used = 1;
    return RAMFS_OK;
}

int ramfs_remove(const char *path)
{
    ramfs_u32 i;
    for (i = 0; i < RAMFS_MAX_FILES; ++i) {
        if (!files[i].used || !string_equal(files[i].path, path)) continue;
        files[i].used = 0;
        files[i].size = 0;
        files[i].path[0] = 0;
        return RAMFS_OK;
    }
    return RAMFS_ERR_PATH;
}

void ramfs_init(void)
{
    ramfs_u32 i;
    for (i = 0; i < RAMFS_MAX_FILES; ++i) {
        files[i].used = 0;
        files[i].size = 0;
    }
    (void)ramfs_write("/bin/hello", ramfs_hello, sizeof(ramfs_hello));
    (void)ramfs_write("/bin/neofetch", ramfs_neofetch, sizeof(ramfs_neofetch));
    (void)ramfs_write("/bin/hello.exe", ramfs_mzhello, sizeof(ramfs_mzhello));
    (void)ramfs_write("/README.txt", (const ramfs_u8 *)ramfs_readme, sizeof(ramfs_readme) - 1);
}
