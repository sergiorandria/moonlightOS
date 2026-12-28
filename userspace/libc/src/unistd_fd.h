/*
 * unistd_fd.h - syscall declarations, fd hooks and file operations.
 *
 * Verbatim split from unistd.c; included only by unistd.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers and
 * weak managed-fd hooks defined in earlier unity headers.
 */
#ifndef LIBC_UNISTD_FD_H
#define LIBC_UNISTD_FD_H

long __ml_ret(long r);
void __ml_poll_signals(void);
void __ml_itimer_check(void);

/* Managed-fd hooks (sysevent.c); weak so unistd links without it. */
__attribute__((weak)) ssize_t __ml_fd_read(int fd, void *buf, size_t n);
__attribute__((weak)) ssize_t __ml_fd_write(int fd, const void *buf,
                                            size_t n);
__attribute__((weak)) int __ml_fd_close(int fd);
__attribute__((weak)) off_t __ml_fd_lseek(int fd, off_t off, int whence);

int close(int fd) {
    if (__ml_fd_close) {
        int r = __ml_fd_close(fd);
        if (r != -2) return r;
    }
    return (int)__ml_ret(__ML_SYS1(LX_SYS_close, fd));
}

ssize_t read(int fd, void *buf, size_t n) {
    if (__ml_fd_read) {
        ssize_t r = __ml_fd_read(fd, buf, n);
        if (r != ML_FD_PASSTHROUGH) return r;
    }
    return (ssize_t)__ml_ret(__ML_SYS3(LX_SYS_read, fd, buf, n));
}

ssize_t write(int fd, const void *buf, size_t n) {
    if (__ml_fd_write) {
        ssize_t r = __ml_fd_write(fd, buf, n);
        if (r != ML_FD_PASSTHROUGH) return r;
    }
    return (ssize_t)__ml_ret(__ML_SYS3(LX_SYS_write, fd, buf, n));
}

off_t lseek(int fd, off_t off, int whence) {
    if (__ml_fd_lseek) {
        off_t r = __ml_fd_lseek(fd, off, whence);
        if (r != (off_t)-2) return r;
    }
    return (off_t)__ml_ret(__ML_SYS3(LX_SYS_lseek, fd, off, whence));
}

ssize_t readv(int fd, const struct iovec *v, int n) {
    return (ssize_t)__ml_ret(__ML_SYS3(LX_SYS_readv, fd, v, n));
}

ssize_t writev(int fd, const struct iovec *v, int n) {
    return (ssize_t)__ml_ret(__ML_SYS3(LX_SYS_writev, fd, v, n));
}

ssize_t pread(int fd, void *buf, size_t n, off_t off) {
    return (ssize_t)__ml_ret(__ML_SYS4(LX_SYS_pread64, fd, buf, n, off));
}

ssize_t pwrite(int fd, const void *buf, size_t n, off_t off) {
    return (ssize_t)__ml_ret(__ML_SYS4(LX_SYS_pwrite64, fd, buf, n, off));
}

int unlink(const char *path) {
    return (int)__ml_ret(
        __ML_SYS3(LX_SYS_unlinkat, LX_AT_FDCWD, path, 0));
}

int access(const char *path, int mode) {
    return (int)__ml_ret(
        __ML_SYS4(LX_SYS_faccessat, LX_AT_FDCWD, path, mode, 0));
}

int chdir(const char *path) {
    return (int)__ml_ret(__ML_SYS1(LX_SYS_chdir, path));
}

char *getcwd(char *buf, size_t n) {
    long r = __ml_ret(__ML_SYS2(LX_SYS_getcwd, buf, n));
    return r < 0 ? 0 : buf;
}

int ftruncate(int fd, off_t len) {
    return (int)__ml_ret(__ML_SYS2(LX_SYS_ftruncate, fd, len));
}

int truncate(const char *path, off_t len) {
    /* No path-based truncate call: open + ftruncate + close. The open
     * must not create (a missing path is ENOENT, not an empty file). */
    int fd = open(path, O_RDWR);
    int r;
    if (fd < 0) return -1;
    r = ftruncate(fd, len);
    {
        int e = errno;
        close(fd);
        if (r != 0) errno = e;
    }
    return r;
}

int isatty(int fd) {
    /* Console fds only (no ioctl yet; the kernel agrees). */
    if (fd >= 0 && fd <= 2) return 1;
    errno = ENOTDIR;
    return 0;
}

/* Weak: host unit tests (test_batch4) provide their own heap-backed
 * pair so stdlib/malloc runs without a kernel; the target link has no
 * other definition, so these are the ones used on rv64. */
__attribute__((weak)) int brk(void *addr) {
    long r = __ml_call6(LX_SYS_brk, (long)addr, 0, 0, 0, 0, 0);
    /* brk returns the break, not errno: failure = unchanged (0 query). */
    if (addr != 0 && r != (long)addr) {
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

__attribute__((weak)) void *sbrk(intptr_t inc) {
    long cur = __ml_call6(LX_SYS_brk, 0, 0, 0, 0, 0, 0);
    long want = cur + (long)inc;
    long got;
    if (inc == 0) return (void *)cur;
    if (want < cur && inc > 0) {
        errno = ENOMEM;
        return (void *)-1;
    }
    got = __ml_call6(LX_SYS_brk, want, 0, 0, 0, 0, 0);
    if (got != want) {
        errno = ENOMEM;
        return (void *)-1;
    }
    return (void *)cur;
}

#endif /* LIBC_UNISTD_FD_H */
