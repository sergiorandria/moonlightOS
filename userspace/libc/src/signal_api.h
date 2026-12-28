/*
 * signal_api.h - signal installation and raise.
 *
 * Verbatim split from signal.c; included only by signal.c in the
 * libc single-TU build. Not standalone: shares handler table and
 * signal masks defined in earlier unity headers.
 */
#ifndef LIBC_SIGNAL_API_H
#define LIBC_SIGNAL_API_H

void (*signal(int sig, void (*fn)(int)))(int) {
    void (*old)(int);
    if (!ml_sig_ok(sig) || sig == SIGKILL || sig == SIGSTOP) {
        errno = EINVAL;
        return SIG_ERR;
    }
    old = ml_handlers[sig];
    ml_handlers[sig] = fn;
    return old ? old : SIG_DFL;
}

int raise(int sig) {
    void (*h)(int);
    if (!ml_sig_ok(sig)) {
        errno = EINVAL;
        return -1;
    }
    h = ml_handlers[sig];
    if (h == SIG_IGN) return 0;
    if ((ml_mask & (1u << (sig - 1))) && sig != SIGKILL) {
        ml_pending |= 1u << (sig - 1);
        if (ml_sfd_hook) ml_sfd_hook(sig);
        return 0;
    }
    if (!h || h == SIG_DFL) {
        /* Default dispositions with no handler: fatal ones park the
         * thread (like exit_group); benign ones are ignored. */
        switch (sig) {
        case SIGABRT:
        case SIGFPE:
        case SIGILL:
        case SIGSEGV:
        case SIGBUS:
        case SIGTRAP:
        case SIGSYS:
            _Exit(128 + sig);
        default:
            return 0;
        }
    }
    h(sig);
    return 0;
}

#endif /* LIBC_SIGNAL_API_H */
