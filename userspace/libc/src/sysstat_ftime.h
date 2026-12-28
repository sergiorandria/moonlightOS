/*
 * sysstat_ftime.h - millisecond wall clock over clock_gettime.
 *
 * Verbatim split from sysstat.c; included only by sysstat.c in the
 * libc single-TU build. Not standalone: shares process-local state
 * and helpers declared in sysstat.c and earlier unity headers.
 */
#ifndef LIBC_SYSSTAT_FTIME_H
#define LIBC_SYSSTAT_FTIME_H

/* ---- ftime (millisecond wall clock over clock_gettime) ---- */

int ftime(struct timeb *tb) {
    struct timespec ts;
    if (!tb) {
        errno = EFAULT;
        return -1;
    }
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return -1;
    tb->time = ts.tv_sec;
    tb->millitm = (unsigned short)(ts.tv_nsec / 1000000L);
    tb->timezone = 0; /* UTC only (matches localtime == gmtime) */
    tb->dstflag = 0;
    return 0;
}

#endif /* LIBC_SYSSTAT_FTIME_H */
