/*
 * host_x86_64_stat.h - x86_64 kernel stat layout and size assertion.
 *
 * Verbatim split from host_x86_64.c; included only by host_x86_64.c
 * inside the x86_64 host gate. Not standalone: shares stat layout,
 * syscall helper and number translation in this TU.
 */
#ifndef LIBC_HOST_X86_64_STAT_H
#define LIBC_HOST_X86_64_STAT_H

/* x86_64 kernel struct stat (asm/stat.h), 144 bytes.  lx_stat_t is the
 * 128-byte rv64 layout used by the rest of the libc, so newfstatat/fstat
 * land in a temporary and are converted below. */
struct host_timespec {
    int64_t tv_sec;
    int64_t tv_nsec;
};

struct host_stat {
    uint64_t st_dev;
    uint64_t st_ino;
    uint64_t st_nlink;
    uint32_t st_mode;
    uint32_t st_uid;
    uint32_t st_gid;
    uint32_t __pad0;
    uint64_t st_rdev;
    int64_t st_size;
    int64_t st_blksize;
    int64_t st_blocks;
    struct host_timespec st_atim;
    struct host_timespec st_mtim;
    struct host_timespec st_ctim;
    int64_t __unused[3];
};

_Static_assert(sizeof(struct host_stat) == 144, "x86_64 stat layout");

#endif /* LIBC_HOST_X86_64_STAT_H */
