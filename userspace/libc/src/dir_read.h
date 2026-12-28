/*
 * dir_read.h - closedir, dirfd and buffered readdir.
 *
 * Verbatim split from dir.c; included only by dir.c in the libc
 * single-TU build. Not standalone: shares kernel dirent layout and
 * directory helpers defined in earlier unity headers.
 */
#ifndef LIBC_DIR_READ_H
#define LIBC_DIR_READ_H

int closedir(DIR *d) {
    int fd, r;
    if (!d) {
        errno = EBADF;
        return -1;
    }
    fd = d->fd;
    free(d);
    r = close(fd);
    return r;
}

int dirfd(DIR *d) {
    if (!d) {
        errno = EINVAL;
        return -1;
    }
    return d->fd;
}

struct dirent *readdir(DIR *d) {
    long r;
    ml_dirent64_t *k;
    if (!d) return 0;
    if (d->eof) return 0;
    if (d->pos >= d->len) {
        r = __ml_call6(LX_SYS_getdents64, d->fd, (long)d->buf,
                       sizeof(d->buf), 0, 0, 0);
        if (r < 0) {
            __ml_ret(r);
            return 0;
        }
        if (r == 0) {
            d->eof = 1;
            return 0;
        }
        d->len = (unsigned)r;
        d->pos = 0;
    }
    k = (ml_dirent64_t *)(d->buf + d->pos);
    d->pos += k->d_reclen ? k->d_reclen : sizeof(ml_dirent64_t);
    d->off = k->d_off;
    d->cur.d_ino = k->d_ino;
    d->cur.d_off = k->d_off;
    d->cur.d_reclen = k->d_reclen;
    d->cur.d_type = k->d_type;
    memcpy(d->cur.d_name, k->d_name, 32);
    return &d->cur;
}

#endif /* LIBC_DIR_READ_H */
