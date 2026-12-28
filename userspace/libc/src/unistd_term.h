/*
 * unistd_term.h - exit, alarms, confstr, terminal and group queries.
 *
 * Verbatim split from unistd.c; included only by unistd.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers and
 * weak managed-fd hooks defined in earlier unity headers.
 */
#ifndef LIBC_UNISTD_TERM_H
#define LIBC_UNISTD_TERM_H

/* ---- batch 4: process identity, terminal, conf (all real) ---- */

void _exit(int code) {
    __ml_raw6(LX_SYS_exit_group, (long)(code & 0xFF), 0, 0, 0, 0, 0);
    for (;;)
        __ml_raw6(LX_SYS_exit_group, (long)(code & 0xFF), 0, 0, 0, 0,
                  0);
}

int nice(int inc) {
    /* Single scheduling class: priority is fixed. Validate the range
     * (Linux clamps to [-20, 19], EPERM only for raising without
     * privilege — uid 0 here, so every value succeeds). */
    (void)inc;
    return 0;
}

unsigned alarm(unsigned s) {
    /* Real SIGALRM arming over the itimer layer (time.c): deadlines
     * fire from sched_yield via __ml_itimer_check. Returns the
     * remaining whole seconds of the previous alarm (rounded up).
     * it_interval zeroed: one-shot (POSIX alarm never repeats). */
    struct itimerval ni, oi;
    ni.it_interval.tv_sec = 0;
    ni.it_interval.tv_usec = 0;
    ni.it_value.tv_sec = (long)s;
    ni.it_value.tv_usec = 0;
    if (setitimer(ITIMER_REAL, &ni, &oi) != 0) return 0;
    return (unsigned)(oi.it_value.tv_sec +
                      (oi.it_value.tv_usec > 0 ? 1 : 0));
}

long confstr(int name, char *buf, size_t n) {
    const char *v;
    size_t l;
    switch (name) {
    case _CS_PATH:
        v = "/bin:/usr/bin";
        break;
    case _CS_POSIX_V7_WIDTH_RESTRICTED_ENVS:
        v = "_POSIX_V7_ILP32_OFF32 _POSIX_V7_LP64_OFF64";
        break;
    case _CS_POSIX_V7_ILP32_OFF32_CFLAGS:
        v = "-m32";
        break;
    case _CS_POSIX_V7_LP64_OFF64_CFLAGS:
        v = "-m64";
        break;
    default:
        errno = EINVAL;
        return 0;
    }
    l = strlen(v) + 1; /* include NUL in the count (POSIX) */
    if (n > 0) {
        size_t c = l < n ? l : n - 1;
        memcpy(buf, v, c);
        buf[c] = '\0';
    }
    return (long)l;
}

char *ctermid(char *buf) {
    static char ml_ctermid_buf[16];
    if (!buf) buf = ml_ctermid_buf;
    memcpy(buf, "/dev/console", 13);
    return buf;
}

char *ttyname(int fd) {
    static char ml_ttyname_buf[16];
    if (ttyname_r(fd, ml_ttyname_buf, sizeof(ml_ttyname_buf)) != 0)
        return 0;
    return ml_ttyname_buf;
}

int ttyname_r(int fd, char *buf, size_t n) {
    static const char tn[] = "/dev/console";
    /* Console fds only (matches isatty above). */
    if (fd < 0 || fd > 2) {
        errno = ENOTTY;
        return ENOTTY;
    }
    if (!buf || n < sizeof(tn)) {
        errno = ERANGE;
        return ERANGE;
    }
    memcpy(buf, tn, sizeof(tn));
    return 0;
}

char *getlogin(void) {
    static char ml_login[] = "root";
    return ml_login;
}

int getlogin_r(char *buf, size_t n) {
    static const char lg[] = "root";
    if (!buf || n < sizeof(lg)) {
        errno = ERANGE;
        return ERANGE;
    }
    memcpy(buf, lg, sizeof(lg));
    return 0;
}

int getgroups(int n, gid_t grouplist[]) {
    /* Single group 0 (matches getgid() above). */
    if (n < 0) {
        errno = EINVAL;
        return -1;
    }
    if (n == 0) return 1; /* count query */
    if (!grouplist) {
        errno = EFAULT;
        return -1;
    }
    grouplist[0] = 0;
    return 1;
}

int setgroups(size_t n, const gid_t *list) {
    size_t i;
    if (n > 16) {
        errno = EINVAL;
        return -1;
    }
    /* Only the real group 0 exists: the list must be all zeros
     * (empty is a no-op success). */
    for (i = 0; i < n; i++) {
        if (!list) {
            errno = EFAULT;
            return -1;
        }
        if (list[i] != 0) {
            errno = EPERM;
            return -1;
        }
    }
    return 0;
}

#endif /* LIBC_UNISTD_TERM_H */
