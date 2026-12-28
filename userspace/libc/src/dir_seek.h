/*
 * dir_seek.h - telldir, seekdir, rewinddir and entry comparators.
 *
 * Verbatim split from dir.c; included only by dir.c in the libc
 * single-TU build. Not standalone: shares kernel dirent layout and
 * directory helpers defined in earlier unity headers.
 */
#ifndef LIBC_DIR_SEEK_H
#define LIBC_DIR_SEEK_H

long telldir(DIR *d) {
    if (!d) {
        errno = EBADF;
        return -1;
    }
    return d->off;
}

void seekdir(DIR *d, long off) {
    if (!d || off < 0) return;
    __ml_ret(__ml_call6(LX_SYS_lseek, d->fd, off, 0, 0, 0, 0));
    d->off = off;
    d->len = 0;
    d->pos = 0;
    d->eof = 0;
}

void rewinddir(DIR *d) {
    if (d) seekdir(d, 0);
}

int alphasort(const struct dirent **a, const struct dirent **b) {
    return strcmp((*a)->d_name, (*b)->d_name);
}

/* versionsort: numeric runs compare by value, ties by length. */
int versionsort(const struct dirent **a, const struct dirent **b) {
    const char *x = (*a)->d_name, *y = (*b)->d_name;
    while (*x && *y) {
        if (*x >= '0' && *x <= '9' && *y >= '0' && *y <= '9') {
            unsigned long vx = 0, vy = 0;
            while (*x == '0') x++;
            while (*y == '0') y++;
            while (*x >= '0' && *x <= '9') {
                vx = vx * 10 + (unsigned)(*x - '0');
                x++;
            }
            while (*y >= '0' && *y <= '9') {
                vy = vy * 10 + (unsigned)(*y - '0');
                y++;
            }
            if (vx != vy) return vx < vy ? -1 : 1;
        } else if (*x != *y) {
            return (unsigned char)*x < (unsigned char)*y ? -1 : 1;
        } else {
            x++;
            y++;
        }
    }
    if (*x) return 1;
    if (*y) return -1;
    return 0;
}

#endif /* LIBC_DIR_SEEK_H */
