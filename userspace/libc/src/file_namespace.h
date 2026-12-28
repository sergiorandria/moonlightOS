/*
 * file_namespace.h - directory, symlink, link and node operations.
 *
 * Verbatim split from file.c; included only by file.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers
 * and file state defined in earlier unity headers.
 */
#ifndef LIBC_FILE_NAMESPACE_H
#define LIBC_FILE_NAMESPACE_H

/* ---- namespace ops: real VFS nodes (dirs, symlinks, fifos) ---- */

int rmdir(const char *path) {
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    return (int)__ml_ret(
        __ML_SYS3(LX_SYS_unlinkat, LX_AT_FDCWD, path, LX_AT_REMOVEDIR));
}

int mkdir(const char *path, mode_t mode) {
    (void)mode; /* owner model: dirs are always 0755 */
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    return (int)__ml_ret(
        __ML_SYS3(LX_SYS_mkdirat, LX_AT_FDCWD, path, 0755));
}

int mkdirat(int dirfd, const char *path, unsigned mode) {
    if (dirfd != AT_FDCWD) {
        errno = EBADF;
        return -1;
    }
    return mkdir(path, (mode_t)mode);
}

int symlink(const char *oldp, const char *newp) {
    if (!oldp || !newp) {
        errno = EFAULT;
        return -1;
    }
    return (int)__ml_ret(
        __ML_SYS3(LX_SYS_symlinkat, oldp, LX_AT_FDCWD, newp));
}

int symlinkat(const char *target, int dirfd, const char *path) {
    if (dirfd != AT_FDCWD) {
        errno = EBADF;
        return -1;
    }
    return symlink(target, path);
}

int link(const char *oldp, const char *newp) {
    if (!oldp || !newp) {
        errno = EFAULT;
        return -1;
    }
    return (int)__ml_ret(
        __ML_SYS6(LX_SYS_linkat, LX_AT_FDCWD, oldp, LX_AT_FDCWD, newp,
                  0, 0));
}

int linkat(int olddir, const char *oldp, int newdir, const char *newp,
           int flags) {
    if (olddir != AT_FDCWD || newdir != AT_FDCWD) {
        errno = EBADF;
        return -1;
    }
    return (int)__ml_ret(
        __ML_SYS6(LX_SYS_linkat, olddir, oldp, newdir, newp, flags, 0));
}

ssize_t readlink(const char *path, char *buf, size_t n) {
    return readlinkat(AT_FDCWD, path, buf, (unsigned)n);
}

ssize_t readlinkat(int dirfd, const char *path, char *buf, unsigned n) {
    if (!path || !buf) {
        errno = EFAULT;
        return -1;
    }
    return (ssize_t)__ml_ret(
        __ML_SYS4(LX_SYS_readlinkat, dirfd, path, buf, n));
}

int mkfifo(const char *path, mode_t mode) {
    (void)mode;
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_mknodat, LX_AT_FDCWD, path, 0010000, 0));
}

int mkfifoat(int dirfd, const char *path, mode_t mode) {
    if (dirfd != AT_FDCWD) {
        errno = EBADF;
        return -1;
    }
    return mkfifo(path, mode);
}

int mknod(const char *path, mode_t mode, dev_t dev) {
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_mknodat, LX_AT_FDCWD, path, mode, dev));
}

int mknodat(int dirfd, const char *path, mode_t mode, dev_t dev) {
    if (dirfd != AT_FDCWD) {
        errno = EBADF;
        return -1;
    }
    return mknod(path, mode, dev);
}

#endif /* LIBC_FILE_NAMESPACE_H */
