/*
 * utmpx_state.h - accounting file state and stream control operations.
 *
 * Verbatim split from utmpx.c; included only by utmpx.c in the libc
 * single-TU build. Not standalone: shares file, descriptor, slot and
 * current-record state defined in earlier unity headers.
 */
#ifndef LIBC_UTMPX_STATE_H
#define LIBC_UTMPX_STATE_H

static char ml_utmp_file[256] = _PATH_UTMP;
static int ml_utmp_fd = -1;
static long ml_utmp_slot = 0;
static struct utmpx ml_utmp_cur;

int utmpxname(const char *file) {
    size_t n;
    if (!file) {
        errno = EINVAL;
        return -1;
    }
    n = strlen(file) + 1;
    if (n > sizeof(ml_utmp_file)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (ml_utmp_fd >= 0) close(ml_utmp_fd);
    ml_utmp_fd = -1;
    ml_utmp_slot = 0;
    memcpy(ml_utmp_file, file, n);
    return 0;
}

void setutxent(void) {
    if (ml_utmp_fd >= 0) {
        lseek(ml_utmp_fd, 0, SEEK_SET);
    }
    ml_utmp_slot = 0;
}

void endutxent(void) {
    if (ml_utmp_fd >= 0) {
        close(ml_utmp_fd);
        ml_utmp_fd = -1;
    }
    ml_utmp_slot = 0;
}

#endif /* LIBC_UTMPX_STATE_H */
