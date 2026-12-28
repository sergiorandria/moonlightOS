/*
 * aio_suspend.h - polling suspension and list submission.
 *
 * Verbatim split from aio.c; included only by aio.c in the libc
 * single-TU build. Not standalone: shares queue, workers and
 * submission helpers defined in earlier unity headers.
 */
#ifndef LIBC_AIO_SUSPEND_H
#define LIBC_AIO_SUSPEND_H

int aio_suspend(const struct aiocb *const *list, int n,
                const struct timespec *timeout) {
    long long deadline = 0;
    int i;
    if (!list || n < 0) {
        errno = EINVAL;
        return -1;
    }
    if (timeout) {
        struct timespec now;
        if (timeout->tv_nsec < 0 || timeout->tv_nsec >= 1000000000L) {
            errno = EINVAL;
            return -1;
        }
        clock_gettime(CLOCK_REALTIME, &now);
        deadline = (now.tv_sec + timeout->tv_sec) * 1000000000LL +
                   now.tv_nsec + timeout->tv_nsec;
    }
    for (;;) {
        int alldone = 1;
        for (i = 0; i < n; i++) {
            const struct aiocb *cb = list[i];
            if (!cb) continue;
            if (!cb->__ml_done) {
                alldone = 0;
                break;
            }
        }
        if (alldone) return 0;
        if (timeout) {
            struct timespec now, sl = {0, 1000000L};
            long long now_ns;
            clock_gettime(CLOCK_REALTIME, &now);
            now_ns = now.tv_sec * 1000000000LL + now.tv_nsec;
            if (now_ns >= deadline) {
                errno = EAGAIN;
                return -1;
            }
            nanosleep(&sl, 0);
        } else {
            struct timespec sl = {0, 1000000L};
            nanosleep(&sl, 0);
        }
    }
}

int lio_listio(int mode, struct aiocb *const *list, int n,
               struct sigevent *sig) {
    int i, submitted = 0;
    if (!list || n < 0 || (mode != LIO_WAIT && mode != LIO_NOWAIT)) {
        errno = EINVAL;
        return -1;
    }
    for (i = 0; i < n; i++) {
        struct aiocb *cb = (struct aiocb *)list[i];
        int op, r;
        if (!cb) continue;
        if (cb->aio_lio_opcode == LIO_READ) op = LIO_READ;
        else if (cb->aio_lio_opcode == LIO_WRITE) op = LIO_WRITE;
        else op = LIO_NOP;
        r = ml_aio_submit(cb, op);
        if (r != 0) {
            errno = EIO;
            return -1;
        }
        submitted++;
    }
    if (mode == LIO_WAIT) {
        if (aio_suspend((const struct aiocb *const *)list, n, 0) != 0)
            return -1;
    }
    if (sig && sig->sigev_notify == SIGEV_SIGNAL && submitted)
        raise(sig->sigev_signo);
    return 0;
}

#endif /* LIBC_AIO_SUSPEND_H */
