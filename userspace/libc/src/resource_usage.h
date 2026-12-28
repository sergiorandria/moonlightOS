/*
 * resource_usage.h - rusage, times and single-user priority operations.
 *
 * Verbatim split from resource.c; included only by resource.c in
 * the libc single-TU build. Not standalone: shares the stored
 * rlimit table defined in earlier unity headers.
 */
#ifndef LIBC_RESOURCE_USAGE_H
#define LIBC_RESOURCE_USAGE_H

int getrusage(int who, struct rusage *r) {
    struct timespec ts;
    /* Image end from the linker script (weak: host unit tests link
     * without user.ld, so guard for NULL). */
    extern char _user_end[] __attribute__((weak));
    if (!r || (who != RUSAGE_SELF && who != RUSAGE_CHILDREN)) {
        errno = EINVAL;
        return -1;
    }
    memset(r, 0, sizeof(*r));
    if (who == RUSAGE_CHILDREN) return 0; /* no reaped stats kept */
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0) {
        r->ru_utime.tv_sec = ts.tv_sec;
        r->ru_utime.tv_usec = ts.tv_nsec / 1000;
    }
    /* maxrss: current break minus image end, in KiB. */
    {
        long brk = __ml_call6(LX_SYS_brk, 0, 0, 0, 0, 0, 0);
        if (_user_end && brk > (long)_user_end)
            r->ru_maxrss = (brk - (long)_user_end) / 1024;
    }
    return 0;
}

clock_t times(struct tms *t) {
    struct timespec ts;
    long long ticks;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return (clock_t)-1;
    ticks = ts.tv_sec * 100 + ts.tv_nsec / 10000000L;
    if (t) {
        t->tms_utime = (clock_t)ticks;
        t->tms_stime = 0;
        t->tms_cutime = 0;
        t->tms_cstime = 0;
    }
    return (clock_t)ticks;
}

int getpriority(int which, id_t who) {
    (void)who;
    if (which < 0 || which > 2) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

int setpriority(int which, id_t who, int prio) {
    (void)who;
    (void)prio;
    if (which < 0 || which > 2) {
        errno = EINVAL;
        return -1;
    }
    /* Single scheduling class: accept, like nice() succeeding. */
    return 0;
}

#endif /* LIBC_RESOURCE_USAGE_H */
