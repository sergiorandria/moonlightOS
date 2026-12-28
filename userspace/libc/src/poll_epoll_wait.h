/*
 * poll_epoll_wait.h - epoll wait family.
 *
 * Verbatim split from poll.c; included only by poll.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * fd sets and epoll state defined in earlier unity headers.
 */
#ifndef LIBC_POLL_EPOLL_WAIT_H
#define LIBC_POLL_EPOLL_WAIT_H

static int ml_ep_wait(int epfd, struct epoll_event *ev, int maxev,
                      long long timeout_ns) {
    ml_epoll_t *ep;
    struct pollfd pf[FD_SETSIZE];
    unsigned i, n = 0;
    long long deadline = -1;
    ml_ep_lock_fn();
    ep = ml_ep_find(epfd, 0);
    if (!ep || !ev || maxev <= 0) {
        ml_ep_unlock_fn();
        errno = EINVAL;
        return -1;
    }
    for (i = 0; i < ep->n && n < FD_SETSIZE; i++) {
        pf[n].fd = ep->items[i].fd;
        pf[n].events = 0;
        if (ep->items[i].events & EPOLLIN) pf[n].events |= POLLIN;
        if (ep->items[i].events & EPOLLOUT) pf[n].events |= POLLOUT;
        if (ep->items[i].events & EPOLLPRI) pf[n].events |= POLLPRI;
        pf[n].revents = 0;
        n++;
    }
    ml_ep_unlock_fn();
    if (timeout_ns >= 0) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        deadline = now.tv_sec * 1000000000LL + now.tv_nsec + timeout_ns;
    }
    for (;;) {
        struct {
            long sec;
            long nsec;
        } ts, *tp = 0;
        long r;
        int got = 0;
        unsigned k;
        if (timeout_ns >= 0) {
            struct timespec now;
            long long left;
            clock_gettime(CLOCK_MONOTONIC, &now);
            left = deadline - (now.tv_sec * 1000000000LL + now.tv_nsec);
            if (left <= 0 && timeout_ns > 0) left = 0;
            if (timeout_ns == 0) left = 0;
            ts.sec = (long)(left / 1000000000LL);
            ts.nsec = (long)(left % 1000000000LL);
            tp = &ts;
        }
        r = __ml_call6(LX_SYS_ppoll, (long)pf, (long)n, (long)tp, 0, 0,
                       0);
        if (r < 0 && r >= -4095 && (int)-r != 0) {
            /* EINTR restarts unless the deadline passed. */
        }
        ml_ep_lock_fn();
        ep = ml_ep_find(epfd, 0);
        if (ep) {
            for (k = 0; k < n && got < maxev; k++) {
                unsigned mask = 0;
                if (pf[k].revents & POLLIN) mask |= EPOLLIN;
                if (pf[k].revents & POLLOUT) mask |= EPOLLOUT;
                if (pf[k].revents & POLLPRI) mask |= EPOLLPRI;
                if (pf[k].revents & POLLERR) mask |= EPOLLERR;
                if (pf[k].revents & POLLHUP) mask |= EPOLLHUP;
                if (pf[k].revents & POLLNVAL) mask |= EPOLLERR;
                if (!mask) continue;
                /* Map back to the interest entry. */
                for (i = 0; i < ep->n; i++) {
                    if (ep->items[i].fd == pf[k].fd) {
                        ev[got].events = mask & ep->items[i].events;
                        if (mask & (EPOLLERR | EPOLLHUP))
                            ev[got].events |= mask & (EPOLLERR | EPOLLHUP);
                        if (ev[got].events) {
                            ev[got].data = ep->items[i].data;
                            got++;
                        }
                        break;
                    }
                }
            }
        }
        ml_ep_unlock_fn();
        if (got > 0) return got;
        if (timeout_ns == 0) return 0;
        if (timeout_ns > 0) {
            struct timespec now;
            long long left;
            clock_gettime(CLOCK_MONOTONIC, &now);
            left = deadline - (now.tv_sec * 1000000000LL + now.tv_nsec);
            if (left <= 0) return 0;
        }
        sched_yield();
    }
}

int epoll_wait(int epfd, struct epoll_event *ev, int maxev,
               int timeout_ms) {
    long long to;
    if (timeout_ms < -1 || maxev <= 0) {
        errno = EINVAL;
        return -1;
    }
    to = timeout_ms < 0 ? -1 : (long long)timeout_ms * 1000000LL;
    return ml_ep_wait(epfd, ev, maxev, to);
}

int epoll_pwait(int epfd, struct epoll_event *ev, int maxev,
                int timeout_ms, const void *sigmask) {
    (void)sigmask;
    return epoll_wait(epfd, ev, maxev, timeout_ms);
}

#endif /* LIBC_POLL_EPOLL_WAIT_H */
