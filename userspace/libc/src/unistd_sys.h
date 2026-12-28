/*
 * unistd_sys.h - process ids, query helpers, sleeping and vectored IO.
 *
 * Verbatim split from unistd.c; included only by unistd.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers and
 * weak managed-fd hooks defined in earlier unity headers.
 */
#ifndef LIBC_UNISTD_SYS_H
#define LIBC_UNISTD_SYS_H

int getpid(void) { return (int)__ML_SYS0(LX_SYS_getpid); }

int getppid(void) { return (int)__ML_SYS0(LX_SYS_getppid); }

int getuid(void) { return (int)__ML_SYS0(LX_SYS_getuid); }

int geteuid(void) { return (int)__ML_SYS0(LX_SYS_geteuid); }

int getgid(void) { return (int)__ML_SYS0(LX_SYS_getgid); }

int getegid(void) { return (int)__ML_SYS0(LX_SYS_getegid); }

int gettid(void) { return (int)__ML_SYS0(LX_SYS_gettid); }

long getpagesize(void) { return 4096; }

long sysconf(int name) {
    /* Only true answers (documented): single hart, fixed page, 16 fds. */
    switch (name) {
    case _SC_PAGESIZE:
        return 4096;
    case _SC_NPROCESSORS_ONLN:
        return 1;
    case _SC_OPEN_MAX:
        return OPEN_MAX;
    case _SC_IOV_MAX:
        return IOV_MAX;
    case _SC_CLK_TCK:
        return 10000000; /* CLINT 10 MHz (see docs/LINUX.md) */
    default:
        errno = EINVAL;
        return -1;
    }
}

void swab(const void *from, void *to, ssize_t n) {
    const char *f = from;
    char *t = to;
    if (!from || !to || n < 0) return;
    for (; n > 1; n -= 2, f += 2, t += 2) {
        t[0] = f[1];
        t[1] = f[0];
    }
}

int sched_yield(void) {
    /* Raw (no EAGAIN retry): yielding is how budget is handed back;
     * retrying it would spin instead of parking. Afterwards, collect
     * any kernel-queued cross-thread signals into local delivery. */
    int r = (int)__ml_ret(__ml_raw6(LX_SYS_sched_yield, 0, 0, 0, 0, 0, 0));
    __ml_poll_signals();
    __ml_itimer_check();
    return r;
}

int uname(struct utsname *u) {
    return (int)__ml_ret(__ML_SYS1(LX_SYS_uname, u));
}

_Static_assert(sizeof(struct utsname) == sizeof(lx_utsname_t),
               "utsname layouts diverge");

unsigned sleep(unsigned s) {
    struct {
        long sec;
        long nsec;
    } req, rem;
    if (s == 0) {
        sched_yield();
        return 0;
    }
    req.sec = (long)s;
    req.nsec = 0;
    /* Real tick sleep; EINTR reports the unslept remainder. */
    if (__ml_ret(__ml_call6(LX_SYS_nanosleep, (long)&req, (long)&rem, 0,
                            0, 0, 0)) == 0)
        return 0;
    if (errno == EINTR) {
        long left = rem.sec + (rem.nsec > 0 ? 1 : 0);
        return left > 0 ? (unsigned)left : 1;
    }
    return 0;
}

int usleep(unsigned us) {
    struct {
        long sec;
        long nsec;
    } req;
    req.sec = (long)(us / 1000000u);
    req.nsec = (long)((us % 1000000u) * 1000u);
    return (int)__ml_ret(__ml_call6(LX_SYS_nanosleep, (long)&req, 0, 0, 0,
                                    0, 0));
}

/* fsync/fdatasync/sync live in proc.c (single definition; the store
 * is write-through, so validating the fd via fstat is the whole job). */

/* ---- vector positional I/O over pread/pwrite ---- */

ssize_t preadv(int fd, const struct iovec *v, int n, off_t off) {
    size_t total = 0;
    int i;
    if (!v || n < 0) {
        errno = EINVAL;
        return -1;
    }
    for (i = 0; i < n; i++) {
        ssize_t r;
        if (v[i].iov_len == 0) continue;
        r = pread(fd, v[i].iov_base, v[i].iov_len,
                  off + (off_t)total);
        if (r < 0) return total ? (ssize_t)total : -1;
        if (r == 0) break;
        total += (size_t)r;
        if ((size_t)r < v[i].iov_len) break;
    }
    return (ssize_t)total;
}

ssize_t pwritev(int fd, const struct iovec *v, int n, off_t off) {
    size_t total = 0;
    int i;
    if (!v || n < 0) {
        errno = EINVAL;
        return -1;
    }
    for (i = 0; i < n; i++) {
        ssize_t r;
        if (v[i].iov_len == 0) continue;
        r = pwrite(fd, v[i].iov_base, v[i].iov_len,
                   off + (off_t)total);
        if (r < 0) return total ? (ssize_t)total : -1;
        total += (size_t)r;
        if ((size_t)r < v[i].iov_len) break;
    }
    return (ssize_t)total;
}

#endif /* LIBC_UNISTD_SYS_H */
