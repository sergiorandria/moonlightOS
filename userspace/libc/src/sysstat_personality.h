/*
 * sysstat_personality.h - process-local execution domain state and setter.
 *
 * Verbatim split from sysstat.c; included only by sysstat.c in the
 * libc single-TU build. Not standalone: shares process-local state
 * and helpers declared in sysstat.c and earlier unity headers.
 */
#ifndef LIBC_SYSSTAT_PERSONALITY_H
#define LIBC_SYSSTAT_PERSONALITY_H

/* ---- personality (process-local execution domain) ---- */

static unsigned long ml_persona = PER_LINUX;

int personality(unsigned long persona) {
    unsigned long old = ml_persona;
    if (persona == 0xFFFFFFFFul) return (int)old; /* query */
    /* Low 16 bits are the execution domain: only PER_LINUX exists. */
    if ((persona & 0xFFFFul) != PER_LINUX) {
        errno = EINVAL;
        return -1;
    }
    /* Only flag bits with process-local meaning are accepted. */
    if (persona & ~(0xFFFFul | (unsigned long)(UNAME26 |
                                               ADDR_NO_RANDOMIZE |
                                               ADDR_COMPAT_LAYOUT |
                                               READ_IMPLIES_EXEC |
                                               MMAP_PAGE_ZERO |
                                               ADDR_LIMIT_3GB |
                                               PER_CLEAR_ON_SETID))) {
        errno = EINVAL;
        return -1;
    }
    ml_persona = persona;
    return (int)old;
}

#endif /* LIBC_SYSSTAT_PERSONALITY_H */
