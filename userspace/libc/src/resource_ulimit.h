/*
 * resource_ulimit.h - legacy ulimit over the rlimit table.
 *
 * Verbatim split from resource.c; included only by resource.c in
 * the libc single-TU build. Not standalone: shares the stored
 * rlimit table defined in earlier unity headers.
 */
#ifndef LIBC_RESOURCE_ULIMIT_H
#define LIBC_RESOURCE_ULIMIT_H

/* ---- ulimit (file-size limit via the rlimit table) ---- */

#include <ulimit.h>
#include <stdarg.h>

long ulimit(int cmd, ...) {
    va_list ap;
    long v = 0;
    va_start(ap, cmd);
    if (cmd == UL_SETFSIZE) v = va_arg(ap, long);
    va_end(ap);
    if (cmd == UL_GETFSIZE) {
        struct rlimit r;
        if (getrlimit(RLIMIT_FSIZE, &r) != 0) return -1;
        if (r.rlim_cur == RLIM_INFINITY) return 16384; /* blocks */
        return (long)(r.rlim_cur / 512);
    }
    if (cmd == UL_SETFSIZE) {
        struct rlimit r;
        if (v < 0) {
            errno = EINVAL;
            return -1;
        }
        r.rlim_cur = r.rlim_max = (rlim_t)v * 512;
        if (setrlimit(RLIMIT_FSIZE, &r) != 0) return -1;
        return 0;
    }
    errno = EINVAL;
    return -1;
}

#endif /* LIBC_RESOURCE_ULIMIT_H */
