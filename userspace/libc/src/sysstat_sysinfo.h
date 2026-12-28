/*
 * sysstat_sysinfo.h - uptime, load and RAM sysinfo answers.
 *
 * Verbatim split from sysstat.c; included only by sysstat.c in the
 * libc single-TU build. Not standalone: shares process-local state
 * and helpers declared in sysstat.c and earlier unity headers.
 */
#ifndef LIBC_SYSSTAT_SYSINFO_H
#define LIBC_SYSSTAT_SYSINFO_H

/* ---- sysinfo (uptime/load/ram from the tick clock + heap) ---- */

int sysinfo(struct sysinfo *info) {
    struct sysinfo s;
    struct timespec ts;
    long brk_now = 0, brk_base = 0;
    extern char _user_end[] __attribute__((weak));
    if (!info) {
        errno = EFAULT;
        return -1;
    }
    memset(&s, 0, sizeof(s));
    /* Uptime is the real monotonic clock (0 when the clock is
     * unavailable, e.g. host-sim without a kernel). */
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) s.uptime = (long)ts.tv_sec;
    /* No load tracking on a single hart: the real answer is idle. */
    s.loads[0] = s.loads[1] = s.loads[2] = 0;
    /* RAM geometry: the 256M board (QEMU virt -m 256M, documented in
     * docs/LINUX.md); free = total minus heap consumed past the image
     * end (0 consumed when the break is not observable). */
    s.totalram = 256ul * 1024ul * 1024ul;
    brk_now = __ml_call6(LX_SYS_brk, 0, 0, 0, 0, 0, 0);
    if (_user_end) brk_base = (long)_user_end;
    if (brk_now > 0 && brk_base > 0 && brk_now > brk_base &&
        (unsigned long)(brk_now - brk_base) < s.totalram)
        s.freeram = s.totalram - (unsigned long)(brk_now - brk_base);
    else
        s.freeram = s.totalram;
    s.sharedram = 0;
    s.bufferram = 0;
    s.totalswap = 0;
    s.freeswap = 0;
    s.procs = 1; /* one thread per process, no fork (documented) */
    s.mem_unit = 1;
    *info = s;
    return 0;
}

#endif /* LIBC_SYSSTAT_SYSINFO_H */
