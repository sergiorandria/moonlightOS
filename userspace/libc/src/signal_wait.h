/*
 * signal_wait.h - sigsuspend, pause and synchronous signal waits.
 *
 * Verbatim split from signal.c; included only by signal.c in the
 * libc single-TU build. Not standalone: shares handler table and
 * signal masks defined in earlier unity headers.
 */
#ifndef LIBC_SIGNAL_WAIT_H
#define LIBC_SIGNAL_WAIT_H

int sigsuspend(const sigset_t *mask) {    unsigned saved = ml_mask;
    if (mask) ml_mask = *mask;
    /* Wait for an unblocked pending signal, then restore. */
    for (;;) {
        unsigned ready = ml_pending & ~ml_mask;
        if (ready) {
            int sig = 1;
            while (sig < NSIG && !(ready & (1u << (sig - 1)))) sig++;
            ml_mask = saved;
            ml_pending &= ~(1u << (sig - 1));
            if (ml_handlers[sig] && ml_handlers[sig] != SIG_IGN &&
                ml_handlers[sig] != SIG_DFL)
                ml_handlers[sig](sig);
            errno = EINTR;
            return -1;
        }
        sched_yield();
    }
}

int pause(void) {
    for (;;) {
        unsigned ready = ml_pending & ~ml_mask;
        if (ready) {
            int sig = 1;
            while (sig < NSIG && !(ready & (1u << (sig - 1)))) sig++;
            ml_pending &= ~(1u << (sig - 1));
            if (ml_handlers[sig] && ml_handlers[sig] != SIG_IGN &&
                ml_handlers[sig] != SIG_DFL)
                ml_handlers[sig](sig);
            errno = EINTR;
            return -1;
        }
        sched_yield();
    }
}

/* Synchronously take one signal from the waited set: local pending
 * first, then the kernel queue, then yield-spin until the deadline. */
static int ml_sigwait_once(const sigset_t *set, unsigned long *kmask) {
    unsigned want = set ? *set : 0xFFFFFFFFu;
    unsigned ready = ml_pending & want;
    int sig;
    if (ready) {
        sig = 1;
        while (sig < NSIG && !(ready & (1u << (sig - 1)))) sig++;
        ml_pending &= ~(1u << (sig - 1));
        return sig;
    }
    if (kmask) {
        long r = __ml_raw6(LX_SYS_rt_sigtimedwait, (long)kmask, 0, 0, 0,
                           0, 0);
        if (r > 0 && r < NSIG) return (int)r;
    }
    return 0;
}

int sigwait(const sigset_t *set, int *sig) {
    unsigned long km;
    if (!set || !sig) {
        errno = EINVAL;
        return EINVAL;
    }
    km = *set;
    for (;;) {
        int s = ml_sigwait_once(set, &km);
        if (s > 0) {
            *sig = s;
            return 0;
        }
        sched_yield();
    }
}

int sigwaitinfo(const sigset_t *set, void *info) {
    int sig;
    (void)info;
    return sigwait(set, &sig) == 0 ? sig : -1;
}

int sigtimedwait(const sigset_t *set, void *info,
                 const struct timespec *timeout) {
    unsigned long km;
    long long deadline = -1;
    (void)info;
    if (!set) {
        errno = EINVAL;
        return -1;
    }
    km = *set;
    if (timeout) {
        struct timespec now;
        if (timeout->tv_sec < 0 || timeout->tv_nsec < 0 ||
            timeout->tv_nsec >= 1000000000L) {
            errno = EINVAL;
            return -1;
        }
        clock_gettime(CLOCK_MONOTONIC, &now);
        deadline = (now.tv_sec * 1000000000LL + now.tv_nsec) +
                   timeout->tv_sec * 1000000000LL + timeout->tv_nsec;
    }
    for (;;) {
        int s = ml_sigwait_once(set, &km);
        if (s > 0) return s;
        if (timeout) {
            struct timespec now;
            long long left;
            clock_gettime(CLOCK_MONOTONIC, &now);
            left =
                deadline - (now.tv_sec * 1000000000LL + now.tv_nsec);
            if (left <= 0) {
                errno = EAGAIN;
                return -1;
            }
        }
        sched_yield();
    }
}

#endif /* LIBC_SIGNAL_WAIT_H */
