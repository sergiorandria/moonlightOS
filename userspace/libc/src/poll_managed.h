/*
 * poll_managed.h - managed-fd readiness hook and poll.
 *
 * Verbatim split from poll.c; included only by poll.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * fd sets and epoll state defined in earlier unity headers.
 */
#ifndef LIBC_POLL_MANAGED_H
#define LIBC_POLL_MANAGED_H

long __ml_ret(long r);

__attribute__((weak)) int __ml_fd_poll(int fd, short *revents);

/* Query managed-fd readiness for one entry; 1 if hook handled it. */
static int ml_poll_managed(struct pollfd *p) {
    short rev = 0;
    int r;
    if (!__ml_fd_poll) return 0;
    p->revents = 0;
    r = __ml_fd_poll(p->fd, &rev);
    if (r == -2) return 0;
    if (r != 0) {
        p->revents = POLLNVAL;
        return 1;
    }
    p->revents = (short)(rev & p->events);
    if ((rev & (POLLERR | POLLHUP | POLLNVAL)) &&
        !(p->events & (POLLERR | POLLHUP | POLLNVAL)))
        p->revents |= (short)(rev & (POLLERR | POLLHUP | POLLNVAL));
    return 1;
}

int poll(struct pollfd *fds, unsigned nfds, int timeout_ms) {
    long long to = -1;
    long r;
    unsigned i, nmanaged = 0;
    if (timeout_ms < -1) {
        errno = EINVAL;
        return -1;
    }
    if (timeout_ms >= 0) to = (long long)timeout_ms * 1000000LL;
    if (nfds > 0 && !fds) {
        errno = EFAULT;
        return -1;
    }
    for (i = 0; i < nfds; i++)
        if (fds[i].fd >= ML_FD_BASE) nmanaged++;
    if (nmanaged == 0) {
        struct {
            long sec;
            long nsec;
        } ts, *tp = 0;
        if (timeout_ms >= 0) {
            ts.sec = timeout_ms / 1000;
            ts.nsec = (long)(timeout_ms % 1000) * 1000000L;
            tp = &ts;
        }
        r = __ml_call6(LX_SYS_ppoll, (long)fds, (long)nfds, (long)tp,
                       0, 0, 0);
        return (int)__ml_ret(r);
    }
    /* Mixed set: slice the wait, polling managed fds in-process and
     * kernel fds with a zero-timeout ppoll each round. */
    {
        struct timespec start, now;
        long long deadline = 0;
        int infinite = timeout_ms < 0;
        clock_gettime(CLOCK_MONOTONIC, &start);
        if (!infinite)
            deadline = start.tv_sec * 1000000000LL + start.tv_nsec + to;
        for (;;) {
            int ready = 0;
            for (i = 0; i < nfds; i++) {
                if (fds[i].fd >= ML_FD_BASE) {
                    ml_poll_managed(&fds[i]);
                    if (fds[i].revents) ready++;
                } else {
                    fds[i].revents = 0;
                }
            }
            /* Kernel subset, non-blocking. */
            {
                struct pollfd kf[64];
                unsigned kn = 0, j;
                struct {
                    long sec;
                    long nsec;
                } zts = {0, 0};
                for (i = 0; i < nfds && kn < 64; i++)
                    if (fds[i].fd < ML_FD_BASE) kf[kn++] = fds[i];
                if (kn) {
                    r = __ml_call6(LX_SYS_ppoll, (long)kf, (long)kn,
                                   (long)&zts, 0, 0, 0);
                    if (r > 0) {
                        for (i = 0, j = 0; i < nfds; i++) {
                            if (fds[i].fd < ML_FD_BASE) {
                                fds[i].revents = kf[j++].revents;
                                if (fds[i].revents) ready++;
                            }
                        }
                    } else if (r < 0) {
                        long e = __ml_ret(r);
                        if (e != 0 && errno != EINTR && errno != EAGAIN)
                            return -1;
                    }
                }
            }
            if (ready) return ready;
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (!infinite &&
                now.tv_sec * 1000000000LL + now.tv_nsec >= deadline)
                return 0;
            {
                struct timespec sl = {0, 2000000L}; /* 2ms slice */
                nanosleep(&sl, 0);
            }
        }
    }
}

#endif /* LIBC_POLL_MANAGED_H */
