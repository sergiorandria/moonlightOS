/*
 * signal_mask.h - sigaction, sigprocmask and sigpending.
 *
 * Verbatim split from signal.c; included only by signal.c in the
 * libc single-TU build. Not standalone: shares handler table and
 * signal masks defined in earlier unity headers.
 */
#ifndef LIBC_SIGNAL_MASK_H
#define LIBC_SIGNAL_MASK_H

int sigaction(int sig, const struct sigaction *act, struct sigaction *old) {
    if (!ml_sig_ok(sig) || sig == SIGKILL || sig == SIGSTOP) {
        errno = EINVAL;
        return -1;
    }
    if (old) {
        old->sa_handler = ml_handlers[sig] ? ml_handlers[sig] : SIG_DFL;
        old->sa_mask = 0;
        old->sa_flags = 0;
    }
    if (act) ml_handlers[sig] = act->sa_handler;
    return 0;
}

int sigprocmask(int how, const sigset_t *set, sigset_t *old) {
    if (old) *old = ml_mask;
    if (!set) return 0;
    switch (how) {
    case SIG_BLOCK:
        __ml_sigmask_set(ml_mask | *set);
        break;
    case SIG_UNBLOCK:
        __ml_sigmask_set(ml_mask & ~*set);
        break;
    case SIG_SETMASK:
        __ml_sigmask_set(*set);
        break;
    default:
        errno = EINVAL;
        return -1;
    }
    return 0;
}

int sigpending(sigset_t *set) {
    unsigned long kpend = 0;
    if (!set) {
        errno = EINVAL;
        return -1;
    }
    *set = ml_pending;
    if (__ml_raw6(LX_SYS_rt_sigpending, (long)&kpend, 0, 0, 0, 0, 0) ==
        0)
        *set |= (sigset_t)kpend;
    return 0;
}

#endif /* LIBC_SIGNAL_MASK_H */
