/*
 * fenv_excepts.h - exception flag clear, get, raise, set and test operations.
 *
 * Verbatim split from fenv.c; included only by fenv.c in the libc
 * single-TU build. Not standalone: shares rounding and exception
 * cells defined in earlier unity headers.
 */
#ifndef LIBC_FENV_EXCEPTS_H
#define LIBC_FENV_EXCEPTS_H

int feclearexcept(int excepts) {
    if (excepts & ~FE_ALL_EXCEPT) {
        errno = EINVAL;
        return -1;
    }
    ml_excepts &= ~(unsigned)excepts;
    return 0;
}

int fegetexceptflag(fexcept_t *flagp, int excepts) {
    if (!flagp || (excepts & ~FE_ALL_EXCEPT)) {
        errno = EINVAL;
        return -1;
    }
    *flagp = ml_excepts & (unsigned)excepts;
    return 0;
}

int feraiseexcept(int excepts) {
    if (excepts & ~FE_ALL_EXCEPT) {
        errno = EINVAL;
        return -1;
    }
    ml_excepts |= (unsigned)excepts;
    return 0;
}

int fesetexceptflag(const fexcept_t *flagp, int excepts) {
    if (!flagp || (excepts & ~FE_ALL_EXCEPT)) {
        errno = EINVAL;
        return -1;
    }
    ml_excepts = (ml_excepts & ~(unsigned)excepts) |
                 (*flagp & (unsigned)excepts);
    return 0;
}

int fetestexcept(int excepts) {
    if (excepts & ~FE_ALL_EXCEPT) {
        errno = EINVAL;
        return -1;
    }
    return (int)(ml_excepts & (unsigned)excepts);
}

#endif /* LIBC_FENV_EXCEPTS_H */
