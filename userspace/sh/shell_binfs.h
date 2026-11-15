/*
 * shell_binfs.h - /bin: one file per utility, Linux-style.
 *
 * Linux philosophy: a shell utility is not a private keyword, it is a file
 * you can list, stat, and name in a script. moonsh therefore ships a /bin
 * directory whose entries are the applets it knows.
 *
 * Storage shape is BusyBox's, not coreutils': every /bin/<util> is a hard
 * link to ONE multi-call image (inode VFS_BIN_INODE), which is initrd slot 1
 * (moonsh.elf) - the same binary that carries the applet code. Debian does
 * the same thing with symlinks (/bin/ls -> busybox); sharing an inode keeps
 * the table to one name+inode pair per utility instead of a second copy of
 * the image, which matters because the shell lives inside a 32-page user
 * window and VFS_MAX_NODES is 32.
 *
 * Why an overlay rather than vfs_nodes[] entries: a vfs_node_t carries a
 * VFS_FILE_MAX (1 KB) inline data buffer, so 80 extra nodes would cost ~84 KB
 * of BSS. The applet store below is 8 bytes per entry (~1 KB for the whole
 * catalog) and is read-only: nothing under /bin is created, written, or
 * unlinked by a user.
 *
 * Execution note: V2_INV_SPAWN / V2_INV_EXEC take an initrd index and no
 * argv, so a fresh image cannot be told "you are ls, list -l /". Until an
 * argv-carrying spawn exists, running /bin/<util> dispatches the SAME applet
 * in-process (the fast path). The file is real, named, and executable; the
 * address-space switch is what is missing, not the utility.
 */
#ifndef SHELL_BINFS_H
#define SHELL_BINFS_H

#include <stdint.h>

#include "shell_vfs.h"

/* Every utility links to this inode: initrd slot 1, the multi-call image. */
#define VFS_BIN_INODE 1u

/* Informational size shown by `ls -l /bin`. The applets live inside the
 * moonsh image (build/moonsh.elf), so this is that image's initrd slot size
 * rounded to the 4 KB the packer pads every image to: a shared inode reports
 * ONE size, exactly like a hard-linked file. Refresh it when the shell image
 * crosses a page, the same way any added applet grows it. */
#define VFS_BIN_IMAGE_BYTES 110592UL /* 108104 + 4 KB padding */

/* Catalog capacity. shell_builtins[] is ~80 rows and grows a few per
 * release; VFS_BIN_MAX is a bound, not a target (register() refuses past
 * it rather than corrupting memory). */
#define VFS_BIN_MAX 112

typedef struct
{
    const char *name; /* points into the builtin table: never copied */
    uint16_t inode;   /* hard link target */
} vfs_binlink_t;

static vfs_binlink_t vfs_bin[VFS_BIN_MAX];
static int vfs_bin_len;
static int vfs_bin_ready;

/* A name is a legal filename when it is non-empty, has no '/', and is not
 * "." or "..". "?" and "[" ARE legal file names on Linux, so the shell's
 * help aliases get real entries too. */
static inline int vfs_bin_name_ok(const char *name)
{
    if (!name || name[0] == '\0')
        return 0;
    if (vfs_strcmp(name, ".") == 0 || vfs_strcmp(name, "..") == 0)
        return 0;
    for (const char *p = name; *p; p++)
        if (*p == '/')
            return 0;
    return 1;
}

/* Add one utility to /bin. Idempotent per name (the builtin table has
 * several rows that alias one command, and a re-sync must not duplicate).
 * Returns the catalog slot, or -1 when the name is illegal or the catalog
 * is full. */
static inline int vfs_bin_register(const char *name)
{
    if (!vfs_bin_name_ok(name))
        return -1;
    for (int i = 0; i < vfs_bin_len; i++)
        if (vfs_strcmp(vfs_bin[i].name, name) == 0)
            return i;
    if (vfs_bin_len >= VFS_BIN_MAX) /* bound: VFS_BIN_MAX */
        return -1;
    vfs_bin[vfs_bin_len].name = name;
    vfs_bin[vfs_bin_len].inode = VFS_BIN_INODE;
    return vfs_bin_len++;
}

/* Catalog slot for a bare utility name, or -1. */
static inline int vfs_bin_lookup(const char *name)
{
    if (!name)
        return -1;
    for (int i = 0; i < vfs_bin_len; i++)
        if (vfs_strcmp(vfs_bin[i].name, name) == 0)
            return i;
    return -1;
}

static inline int vfs_bin_count(void)
{
    return vfs_bin_len;
}

static inline const char *vfs_bin_name(int slot)
{
    if (slot < 0 || slot >= vfs_bin_len)
        return (const char *)0;
    return vfs_bin[slot].name;
}

/* "/bin/ls" -> "ls" (the catalog name); NULL for anything that is not a
 * direct /bin child: "/bin", "/bin/", "/bin/a/b", "/tmp/ls". */
static inline const char *vfs_bin_path(const char *path)
{
    static const char prefix[] = "/bin/";
    if (!path)
        return (const char *)0;
    int i = 0;
    while (prefix[i] && path[i] == prefix[i])
        i++;
    if (prefix[i] != '\0') /* path did not start with "/bin/" */
        return (const char *)0;
    const char *name = path + i;
    if (*name == '\0' || vfs_bin_name_ok(name) == 0)
        return (const char *)0;
    return name;
}

/* Canonical full path of a utility, for `which`/error messages. */
static inline void vfs_bin_resolve(const char *name, char *out, int max)
{
    vfs_strcpy(out, "/bin/", max);
    vfs_strcat(out, name, max);
}

#endif /* SHELL_BINFS_H */
