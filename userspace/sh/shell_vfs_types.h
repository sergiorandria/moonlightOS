/*
 * shell_vfs_types.h - node limits, node record, globals, string and time helpers.
 *
 * Verbatim split from shell_vfs.h; included only by shell_vfs.h in the
 * shell single-TU build. Not standalone: shares vfs_nodes[] and the
 * file-scope helpers defined in the earlier unity headers.
 */
#ifndef SHELL_VFS_TYPES_H
#define SHELL_VFS_TYPES_H

#define VFS_MAX_NODES 32
#define VFS_NAME_MAX 28
#define VFS_FILE_MAX 1024
#define VFS_PATH_MAX 96

typedef struct
{
    char name[VFS_NAME_MAX];
    uint8_t is_dir;
    uint8_t in_use;
    uint16_t parent_idx;
    uint32_t size;
    uint64_t mtime;
    char data[VFS_FILE_MAX];
} vfs_node_t;

static vfs_node_t vfs_nodes[VFS_MAX_NODES];
static int vfs_initialized = 0;

/* Helper string routines */
static inline int vfs_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static inline int vfs_strncmp(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++)
    {
        if (a[i] != b[i] || a[i] == '\0')
            return (unsigned char)a[i] - (unsigned char)b[i];
    }
    return 0;
}

static inline int vfs_strlen(const char *s)
{
    int len = 0;
    while (s && s[len])
        len++;
    return len;
}

static inline void vfs_strcpy(char *dst, const char *src, int max)
{
    int i = 0;
    while (src && src[i] && i < max - 1)
    {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static inline void vfs_strcat(char *dst, const char *src, int max)
{
    int dlen = vfs_strlen(dst);
    int i = 0;
    while (src && src[i] && (dlen + i) < max - 1)
    {
        dst[dlen + i] = src[i];
        i++;
    }
    dst[dlen + i] = '\0';
}

/* Time getter for mtime */
static inline uint64_t vfs_get_time(void)
{
#ifdef __riscv
    uint64_t t;
    asm volatile("rdtime %0" : "=r"(t));
    return t;
#else
    static uint64_t tick = 100;
    return ++tick;
#endif
}

#endif /* SHELL_VFS_TYPES_H */
