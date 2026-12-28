/*
 * signal_set.h - sigset operations and signalfd hook registration.
 *
 * Verbatim split from signal.c; included only by signal.c in the
 * libc single-TU build. Not standalone: shares handler table and
 * signal masks defined in earlier unity headers.
 */
#ifndef LIBC_SIGNAL_SET_H
#define LIBC_SIGNAL_SET_H

int sigemptyset(sigset_t *set) {
    if (!set) {
        errno = EINVAL;
        return -1;
    }
    *set = 0;
    return 0;
}

int sigfillset(sigset_t *set) {
    if (!set) {
        errno = EINVAL;
        return -1;
    }
    *set = ML_SIG_ALL;
    return 0;
}

int sigaddset(sigset_t *set, int sig) {
    if (!set || !ml_sig_ok(sig)) {
        errno = EINVAL;
        return -1;
    }
    *set |= 1u << (sig - 1);
    return 0;
}

int sigdelset(sigset_t *set, int sig) {
    if (!set || !ml_sig_ok(sig)) {
        errno = EINVAL;
        return -1;
    }
    *set &= ~(1u << (sig - 1));
    return 0;
}

int sigismember(const sigset_t *set, int sig) {
    if (!set || !ml_sig_ok(sig)) {
        errno = EINVAL;
        return -1;
    }
    return (*set & (1u << (sig - 1))) ? 1 : 0;
}

/* ---- signalfd delivery hook (storage declared at top) ---- */

void __ml_sfd_register(void (*fn)(int)) { ml_sfd_hook = fn; }

#endif /* LIBC_SIGNAL_SET_H */
