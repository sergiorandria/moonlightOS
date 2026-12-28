/*
 * file_open_stat.h - open, stat and statx wrappers.
 *
 * Verbatim split from file.c; included only by file.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers
 * and file state defined in earlier unity headers.
 */
#ifndef LIBC_FILE_OPEN_STAT_H
#define LIBC_FILE_OPEN_STAT_H

long __ml_ret(long r);

/* Kernel lx_stat_t and libc struct stat must agree byte-for-byte. */
_Static_assert(sizeof(struct stat) == 128, "struct stat must be 128 bytes");
_Static_assert(sizeof(struct stat) == sizeof(lx_stat_t),
               "stat layouts diverge");
_Static_assert(__builtin_offsetof(struct stat, st_mode) == 16, "stat mode");
_Static_assert(__builtin_offsetof(struct stat, st_size) == 48, "stat size");
_Static_assert(__builtin_offsetof(struct stat, st_blocks) == 64,
               "stat blocks");
_Static_assert(__builtin_offsetof(lx_stat_t, st_blocks) == 64,
               "lx blocks");

int open(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    (void)mode;
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_openat, LX_AT_FDCWD, path, flags, 0666));
}

int openat(int dirfd, const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    (void)mode;
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_openat, dirfd, path, flags, 0666));
}

int creat(const char *path, int mode) {
    (void)mode;
    return (int)__ml_ret(__ML_SYS4(LX_SYS_openat, LX_AT_FDCWD, path,
                                  O_CREAT | O_WRONLY | O_TRUNC, 0666));
}

int unlinkat(int dirfd, const char *path, int flags) {
    return (int)__ml_ret(__ML_SYS3(LX_SYS_unlinkat, dirfd, path, flags));
}

int stat(const char *path, struct stat *st) {
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_newfstatat, LX_AT_FDCWD, path, st, 0));
}

int lstat(const char *path, struct stat *st) {
    /* With real symlinks, lstat must not follow: pass NOFOLLOW. */
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_newfstatat, LX_AT_FDCWD, path, st,
                  LX_AT_SYMLINK_NOFOLLOW));
}

int fstat(int fd, struct stat *st) {
    return (int)__ml_ret(__ML_SYS2(LX_SYS_fstat, fd, st));
}

int fstatat(int dirfd, const char *path, struct stat *st, int flags) {
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_newfstatat, dirfd, path, st, flags));
}

int statx(int dirfd, const char *path, int flags, unsigned mask,
          struct statx *buf) {
    /* Full mask/flags semantics: the kernel store is synchronous, so
     * SYNC_TYPE bits are accepted and ignored; the returned stx_mask
     * is (requested & BASIC_STATS) — unknown mask bits are EINVAL,
     * unknown flags are EINVAL. AT_EMPTY_PATH with an empty path
     * stats dirfd itself (fstat path). */
    int r;
    if (!buf) {
        errno = EFAULT;
        return -1;
    }
    if (mask & ~STATX_ALL) {
        errno = EINVAL;
        return -1;
    }
    if (flags & ~(AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH |
                  AT_NO_AUTOMOUNT | AT_STATX_SYNC_TYPE)) {
        errno = EINVAL;
        return -1;
    }
    /* Linux: a NULL pathname with AT_EMPTY_PATH operates on dirfd
     * itself; without it, NULL is EFAULT. */
    if (!path) {
        if (!(flags & AT_EMPTY_PATH)) {
            errno = EFAULT;
            return -1;
        }
        path = "";
    }
    if ((flags & AT_EMPTY_PATH) && path[0] == '\0') {
        struct stat st;
        if (dirfd == AT_FDCWD) {
            errno = ENOENT;
            return -1;
        }
        if (fstat(dirfd, &st) != 0) return -1;
        memset(buf, 0, sizeof(*buf));
        buf->stx_mask = mask & STATX_BASIC_STATS;
        buf->stx_mode = (unsigned short)st.st_mode;
        buf->stx_blksize = (unsigned)st.st_blksize;
        buf->stx_nlink = st.st_nlink;
        buf->stx_uid = st.st_uid;
        buf->stx_gid = st.st_gid;
        buf->stx_ino = st.st_ino;
        buf->stx_size = (unsigned long long)(st.st_size >= 0 ? st.st_size : 0);
        buf->stx_blocks = (unsigned long long)(st.st_blocks >= 0 ? st.st_blocks : 0);
        buf->stx_atime.tv_sec = (long long)st.st_atime;
        buf->stx_atime.tv_nsec = (unsigned)st.st_atime_nsec;
        buf->stx_mtime.tv_sec = (long long)st.st_mtime;
        buf->stx_mtime.tv_nsec = (unsigned)st.st_mtime_nsec;
        buf->stx_ctime.tv_sec = (long long)st.st_ctime;
        buf->stx_ctime.tv_nsec = (unsigned)st.st_ctime_nsec;
        buf->stx_dev_major = 1;
        return 0;
    }
    r = (int)__ml_ret(
        __ML_SYS6(LX_SYS_statx, dirfd, path, flags, mask, buf, 0));
    if (r == 0) buf->stx_mask &= mask;
    return r;
}

#endif /* LIBC_FILE_OPEN_STAT_H */
