/*
 * poll_select.h - fd_set operations and select/pselect conversion.
 *
 * Verbatim split from poll.c; included only by poll.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * fd sets and epoll state defined in earlier unity headers.
 */
#ifndef LIBC_POLL_SELECT_H
#define LIBC_POLL_SELECT_H

void FD_CLR(int fd, fd_set *s) {
    if (s && fd >= 0 && fd < FD_SETSIZE) s->bits[0] &= ~(1L << fd);
}

int FD_ISSET(int fd, fd_set *s) {
    if (!s || fd < 0 || fd >= FD_SETSIZE) return 0;
    return (s->bits[0] & (1L << fd)) ? 1 : 0;
}

void FD_SET(int fd, fd_set *s) {
    if (s && fd >= 0 && fd < FD_SETSIZE) s->bits[0] |= 1L << fd;
}

void FD_ZERO(fd_set *s) {
    if (s) s->bits[0] = 0;
}

static int ml_select_common(int nfds, fd_set *r, fd_set *w, fd_set *e,
                            long long timeout_ns) {
    /* Convert fd_sets to a poll list, wait, write back readiness. */
    struct pollfd pf[FD_SETSIZE];
    unsigned n = 0, i;
    long rc;
    long long to = timeout_ns;
    if (nfds < 0 || nfds > FD_SETSIZE) {
        errno = EINVAL;
        return -1;
    }
    for (i = 0; i < (unsigned)nfds; i++) {
        short ev = 0;
        if (r && FD_ISSET((int)i, r)) ev |= POLLIN;
        if (w && FD_ISSET((int)i, w)) ev |= POLLOUT;
        if (e && FD_ISSET((int)i, e)) ev |= POLLPRI;
        if (!ev) continue;
        pf[n].fd = (int)i;
        pf[n].events = ev;
        pf[n].revents = 0;
        n++;
    }
    {
        struct {
            long sec;
            long nsec;
        } ts, *tp = 0;
        if (to >= 0) {
            ts.sec = (long)(to / 1000000000LL);
            ts.nsec = (long)(to % 1000000000LL);
            tp = &ts;
        }
        /* pselect6(fd-less form): use ppoll directly on our list. */
        rc = __ml_call6(LX_SYS_ppoll, (long)pf, (long)n, (long)tp, 0,
                        0, 0);
        if (__ml_ret(rc) != 0 && rc < 0) return -1;
    }
    {
        int ready = 0;
        if (r) FD_ZERO(r);
        if (w) FD_ZERO(w);
        if (e) FD_ZERO(e);
        for (i = 0; i < n; i++) {
            int hit = 0;
            if ((pf[i].revents & (POLLIN | POLLERR | POLLHUP)) && r) {
                FD_SET(pf[i].fd, r);
                hit = 1;
            }
            if ((pf[i].revents & POLLOUT) && w) {
                FD_SET(pf[i].fd, w);
                hit = 1;
            }
            if ((pf[i].revents & POLLPRI) && e) {
                FD_SET(pf[i].fd, e);
                hit = 1;
            }
            if (hit) ready++;
        }
        return ready;
    }
}

int select(int nfds, fd_set *r, fd_set *w, fd_set *e,
           struct timeval *timeout) {
    long long to = -1;
    if (timeout) {
        if (timeout->tv_sec < 0 || timeout->tv_usec < 0 ||
            timeout->tv_usec >= 1000000) {
            errno = EINVAL;
            return -1;
        }
        to = timeout->tv_sec * 1000000000LL +
             timeout->tv_usec * 1000LL;
    }
    return ml_select_common(nfds, r, w, e, to);
}

int pselect(int nfds, fd_set *r, fd_set *w, fd_set *e,
            const struct timespec *timeout, const void *sigmask) {
    long long to = -1;
    (void)sigmask;
    if (timeout) {
        if (timeout->tv_sec < 0 || timeout->tv_nsec < 0 ||
            timeout->tv_nsec >= 1000000000L) {
            errno = EINVAL;
            return -1;
        }
        to = timeout->tv_sec * 1000000000LL + timeout->tv_nsec;
    }
    return ml_select_common(nfds, r, w, e, to);
}

#endif /* LIBC_POLL_SELECT_H */
