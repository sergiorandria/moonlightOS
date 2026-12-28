/*
 * fenv_traps.h - stored trap-enable mask operations.
 *
 * Verbatim split from fenv.c; included only by fenv.c in the libc
 * single-TU build. Not standalone: shares rounding and exception
 * cells defined in earlier unity headers.
 */
#ifndef LIBC_FENV_TRAPS_H
#define LIBC_FENV_TRAPS_H

/* ---- trap enable masks (glibc extensions; soft-float has no trap
 * hardware, so the mask is real stored state reported by
 * fegetexcept; flags still accumulate regardless). ---- */

static unsigned ml_enabled = 0;

int fedisableexcept(int excepts) {
    unsigned old;
    if (excepts & ~FE_ALL_EXCEPT) {
        errno = EINVAL;
        return -1;
    }
    old = ml_enabled;
    ml_enabled &= ~(unsigned)excepts;
    return (int)old;
}

int feenableexcept(int excepts) {
    unsigned old;
    if (excepts & ~FE_ALL_EXCEPT) {
        errno = EINVAL;
        return -1;
    }
    old = ml_enabled;
    ml_enabled |= (unsigned)excepts;
    return (int)old;
}

int fegetexcept(void) { return (int)ml_enabled; }

#endif /* LIBC_FENV_TRAPS_H */
