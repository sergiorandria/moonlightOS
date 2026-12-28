/*
 * fenv_env.h - environment get, set, hold and update operations.
 *
 * Verbatim split from fenv.c; included only by fenv.c in the libc
 * single-TU build. Not standalone: shares rounding and exception
 * cells defined in earlier unity headers.
 */
#ifndef LIBC_FENV_ENV_H
#define LIBC_FENV_ENV_H

int fegetenv(fenv_t *envp) {
    if (!envp) {
        errno = EINVAL;
        return -1;
    }
    envp->mode = ml_round_mode;
    envp->flags = ml_excepts;
    return 0;
}

int fesetenv(const fenv_t *envp) {
    if (!envp) {
        errno = EINVAL;
        return -1;
    }
    if (fesetround((int)envp->mode) != 0) return -1;
    ml_excepts = envp->flags & FE_ALL_EXCEPT;
    return 0;
}

int feholdexcept(fenv_t *envp) {
    if (fegetenv(envp) != 0) return -1;
    ml_excepts = 0;
    return 0;
}

int feupdateenv(const fenv_t *envp) {
    unsigned raised;
    if (!envp) {
        errno = EINVAL;
        return -1;
    }
    raised = ml_excepts;
    if (fesetenv(envp) != 0) return -1;
    ml_excepts |= raised;
    return 0;
}

#endif /* LIBC_FENV_ENV_H */
