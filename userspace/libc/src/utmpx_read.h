/*
 * utmpx_read.h - lazy open and sequential record read.
 *
 * Verbatim split from utmpx.c; included only by utmpx.c in the libc
 * single-TU build. Not standalone: shares file, descriptor, slot and
 * current-record state defined in earlier unity headers.
 */
#ifndef LIBC_UTMPX_READ_H
#define LIBC_UTMPX_READ_H

static int ml_utmp_open(int writable) {
    if (ml_utmp_fd >= 0) return 0;
    ml_utmp_fd = open(ml_utmp_file, writable ? O_RDWR | O_CREAT : O_RDONLY,
                      0644);
    if (ml_utmp_fd < 0) {
        if (!writable && errno == ENOENT) return -1;
        if (writable) return -1;
        return -1;
    }
    return 0;
}

struct utmpx *getutxent(void) {
    ssize_t r;
    if (ml_utmp_open(0) != 0) return 0;
    if (lseek(ml_utmp_fd, ml_utmp_slot * (off_t)sizeof(ml_utmp_cur),
              SEEK_SET) < 0)
        return 0;
    r = read(ml_utmp_fd, &ml_utmp_cur, sizeof(ml_utmp_cur));
    if (r != (ssize_t)sizeof(ml_utmp_cur)) return 0;
    ml_utmp_slot++;
    return &ml_utmp_cur;
}

#endif /* LIBC_UTMPX_READ_H */
