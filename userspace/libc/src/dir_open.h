/*
 * dir_open.h - opendir and fdopendir validation and allocation.
 *
 * Verbatim split from dir.c; included only by dir.c in the libc
 * single-TU build. Not standalone: shares kernel dirent layout and
 * directory helpers defined in earlier unity headers.
 */
#ifndef LIBC_DIR_OPEN_H
#define LIBC_DIR_OPEN_H

DIR *opendir(const char *path) {
    int fd;
    DIR *d;
    if (!path) {
        errno = EINVAL;
        return 0;
    }
    fd = open(path, O_RDONLY | O_DIRECTORY);
    if (fd < 0) {
        /* Not a directory but exists: Linux says ENOTDIR (openat
         * without O_DIRECTORY succeeds on files). */
        if (errno == ENOENT) return 0;
        if (errno == ENOTDIR) return 0;
        return 0;
    }
    d = malloc(sizeof(DIR));
    if (!d) {
        int e = errno;
        close(fd);
        errno = e;
        return 0;
    }
    d->fd = fd;
    d->off = 0;
    d->eof = 0;
    d->len = 0;
    d->pos = 0;
    memset(&d->cur, 0, sizeof(d->cur));
    return d;
}

DIR *fdopendir(int fd) {
    DIR *d;
    struct stat {
        unsigned long long a[16];
    } st;
    (void)st;
    if (fd < 0) {
        errno = EBADF;
        return 0;
    }
    /* Validate the fd first (EBADF for garbage), then require that a
     * directory listing works on it. */
    {
        char probe[sizeof(ml_dirent64_t)];
        long r = __ml_call6(LX_SYS_getdents64, fd, (long)probe,
                            sizeof(probe), 0, 0, 0);
        if (r < 0 && r != 0) {
            /* getdents on a non-dir fd fails ENOTDIR; on a closed fd
             * the lookup fails EBADF. Distinguish via fstat. */
            long f = __ml_call6(LX_SYS_fstat, fd, (long)probe, 0, 0, 0,
                                0);
            if (f < 0) {
                __ml_ret(f);
                return 0;
            }
            /* Valid fd but not listable: rewind probe offset is
             * unchanged (0 bytes consumed on error). */
            errno = ENOTDIR;
            return 0;
        }
        /* Rewind: the probe may have advanced the cursor. */
        __ml_call6(LX_SYS_lseek, fd, 0, 0, 0, 0, 0);
    }
    d = malloc(sizeof(DIR));
    if (!d) return 0;
    d->fd = fd;
    d->off = 0;
    d->eof = 0;
    d->len = 0;
    d->pos = 0;
    memset(&d->cur, 0, sizeof(d->cur));
    return d;
}

#endif /* LIBC_DIR_OPEN_H */
