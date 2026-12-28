/*
 * signal_deliver.h - delivery, kernel polling and mask accessors.
 *
 * Verbatim split from signal.c; included only by signal.c in the
 * libc single-TU build. Not standalone: shares handler table and
 * signal masks defined in earlier unity headers.
 */
#ifndef LIBC_SIGNAL_DELIVER_H
#define LIBC_SIGNAL_DELIVER_H

static void ml_deliver(int sig) {
    void (*h)(int) = ml_handlers[sig];
    if (h == SIG_IGN) return;
    if (!h || h == SIG_DFL) {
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
            return;
        }
    }
    h(sig);
}

/* Drain the kernel's per-thread pending set into the local table
 * (delivering whatever is unblocked). Runs at yield boundaries. */
void __ml_poll_signals(void) {
    int sig, guard = 0;
    for (;;) {
        long r = __ml_raw6(LX_SYS_rt_sigtimedwait, 0, 0, 0, 0, 0, 0);
        if (r <= 0 || r >= NSIG) return; /* empty (or host-sim ENOSYS) */
        if (++guard > 32) return;
        sig = (int)r;
        if (sig == 9) _Exit(128 + 9); /* SIGKILL: uncatchable */
        if (sig == 19) continue; /* SIGSTOP: no job control; drop */
        if (ml_mask & (1u << (sig - 1))) {
            ml_pending |= 1u << (sig - 1);
            if (ml_sfd_hook) ml_sfd_hook(sig);
        } else ml_deliver(sig);
    }
}

static int ml_sig_ok(int sig) { return sig > 0 && sig < NSIG; }

unsigned __ml_sigmask_get(void) { return ml_mask; }

void __ml_sigmask_set(unsigned m) {
    unsigned newly;
    ml_mask = m & ML_SIG_ALL;
    /* Deliver signals unblocked by the restore, in order. */
    newly = ml_pending & ~ml_mask;
    while (newly) {
        int sig = 1;
        while (sig < NSIG && !(newly & (1u << (sig - 1)))) sig++;
        if (sig >= NSIG) break;
        newly &= ~(1u << (sig - 1));
        ml_pending &= ~(1u << (sig - 1));
        if (ml_handlers[sig] && ml_handlers[sig] != SIG_IGN)
            ml_handlers[sig](sig);
    }
}

#endif /* LIBC_SIGNAL_DELIVER_H */
