/*
 * proc_misc.h - hostname, pathconf and sync helpers.
 *
 * Verbatim split from proc.c; included only by proc.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * environment and process state defined in earlier unity headers.
 */
#ifndef LIBC_PROC_MISC_H
#define LIBC_PROC_MISC_H

/* ---- hostname / conf / sync ---- */

/* Weak so proc.c links without unistd.c (host unit tests stub it out
 * by absence: the address test below folds to false). */
__attribute__((weak)) int __ml_hostname_override(char *buf, size_t n);

int gethostname(char *buf, size_t n) {
    struct utsname u;
    size_t l;
    if (!buf || n == 0) {
        errno = EINVAL;
        return -1;
    }
    /* sethostname() override wins when present. */
    if (__ml_hostname_override && __ml_hostname_override(buf, n) == 0)
        return 0;
    if (uname(&u) != 0) return -1;
    l = strlen(u.nodename);
    if (l >= n) {
        memcpy(buf, u.nodename, n - 1);
        buf[n - 1] = '\0';
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(buf, u.nodename, l + 1);
    return 0;
}

long pathconf(const char *path, int name) {
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    if (access(path, F_OK) != 0 && name != _PC_PATH_MAX &&
        name != _PC_NAME_MAX) {
        return -1; /* errno from access (ENOENT) */
    }
    switch (name) {
    case _PC_NAME_MAX:
        return NAME_MAX;
    case _PC_PATH_MAX:
        return PATH_MAX;
    case _PC_PIPE_BUF:
        return 4096;
    default:
        errno = EINVAL;
        return -1;
    }
}

long fpathconf(int fd, int name) {
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    switch (name) {
    case _PC_NAME_MAX:
        return NAME_MAX;
    case _PC_PATH_MAX:
        return PATH_MAX;
    case _PC_PIPE_BUF:
        return 4096;
    default:
        errno = EINVAL;
        return -1;
    }
}

int fsync(int fd) {
    /* Store-through VFS: bytes are in server memory at write() return,
     * so validating the fd (via fstat) is the whole job. */
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    return 0;
}

int fdatasync(int fd) { return fsync(fd); }

void sync(void) {
    /* Nothing to flush (unbuffered libc, store-through VFS). */
}

#endif /* LIBC_PROC_MISC_H */
