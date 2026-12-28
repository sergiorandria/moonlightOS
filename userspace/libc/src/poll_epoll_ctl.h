/*
 * poll_epoll_ctl.h - epoll control operations.
 *
 * Verbatim split from poll.c; included only by poll.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * fd sets and epoll state defined in earlier unity headers.
 */
#ifndef LIBC_POLL_EPOLL_CTL_H
#define LIBC_POLL_EPOLL_CTL_H

int epoll_ctl(int epfd, int op, int fd, struct epoll_event *ev) {
    ml_epoll_t *ep;
    unsigned i;
    ml_ep_lock_fn();
    ep = ml_ep_find(epfd, 0);
    if (!ep) {
        ml_ep_unlock_fn();
        errno = EBADF;
        return -1;
    }
    if (op == EPOLL_CTL_ADD) {
        if (!ev || ep->n >= FD_SETSIZE) {
            ml_ep_unlock_fn();
            errno = ev ? ENOMEM : EINVAL;
            return -1;
        }
        for (i = 0; i < ep->n; i++) {
            if (ep->items[i].fd == fd) {
                ml_ep_unlock_fn();
                errno = EEXIST;
                return -1;
            }
        }
        ep->items[ep->n].fd = fd;
        ep->items[ep->n].events = ev->events;
        ep->items[ep->n].data = ev->data;
        ep->n++;
        ml_ep_unlock_fn();
        return 0;
    }
    if (op == EPOLL_CTL_DEL) {
        for (i = 0; i < ep->n; i++) {
            if (ep->items[i].fd == fd) {
                ep->items[i] = ep->items[ep->n - 1];
                ep->n--;
                ml_ep_unlock_fn();
                return 0;
            }
        }
        ml_ep_unlock_fn();
        errno = ENOENT;
        return -1;
    }
    if (op == EPOLL_CTL_MOD) {
        if (!ev) {
            ml_ep_unlock_fn();
            errno = EINVAL;
            return -1;
        }
        for (i = 0; i < ep->n; i++) {
            if (ep->items[i].fd == fd) {
                ep->items[i].events = ev->events;
                ep->items[i].data = ev->data;
                ml_ep_unlock_fn();
                return 0;
            }
        }
        ml_ep_unlock_fn();
        errno = ENOENT;
        return -1;
    }
    ml_ep_unlock_fn();
    errno = EINVAL;
    return -1;
}

#endif /* LIBC_POLL_EPOLL_CTL_H */
