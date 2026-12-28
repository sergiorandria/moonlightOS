/*
 * sysevent_dispatch.h - managed-fd read/write/close/poll/ioctl dispatch.
 *
 * Verbatim split from sysevent.c; included only by sysevent.c in the libc
 * single-TU build. Not standalone: shares managed-fd table helpers and
 * lock functions defined in earlier unity headers.
 */
#ifndef LIBC_SYSEVENT_DISPATCH_H
#define LIBC_SYSEVENT_DISPATCH_H

/* ================= managed-fd dispatch ================= */

ssize_t __ml_fd_read(int fd, void *buf, size_t n) {
    ml_mfd_t *e;
    if (!buf) {
        errno = EFAULT;
        return -1;
    }
    e = ml_mfd_find(fd);
    if (!e) return ML_FD_PASSTHROUGH;
    switch (e->kind) {
    case ML_FD_EVENT: return ml_event_read(e, buf, n);
    case ML_FD_TIMER: return ml_timer_read(e, buf, n);
    case ML_FD_SIGNAL: return ml_signal_read(e, buf, n);
    case ML_FD_INOTIFY: return ml_inotify_read(e, buf, n);
    }
    return ML_FD_PASSTHROUGH;
}

ssize_t __ml_fd_write(int fd, const void *buf, size_t n) {
    ml_mfd_t *e = ml_mfd_find(fd);
    if (!e) return ML_FD_PASSTHROUGH;
    if (e->kind == ML_FD_EVENT) return ml_event_write(e, buf, n);
    errno = e->kind == ML_FD_INOTIFY ? EBADF : EINVAL;
    if (e->kind == ML_FD_TIMER || e->kind == ML_FD_SIGNAL) errno = EINVAL;
    return -1;
}

int __ml_fd_close(int fd) {
    ml_mfd_t *e = ml_mfd_find(fd);
    if (!e) return -2;
    pthread_mutex_lock(&e->mtx);
    if (e->kind == ML_FD_TIMER && e->u.tm.started && !e->u.tm.joined) {
        e->u.tm.stop = 1;
        pthread_mutex_unlock(&e->mtx);
        pthread_join(e->u.tm.thread, 0);
        pthread_mutex_lock(&e->mtx);
        e->u.tm.joined = 1;
    }
    if (e->kind == ML_FD_SIGNAL) {
        free(e->u.sg.pending);
        e->u.sg.pending = 0;
        e->u.sg.plen = e->u.sg.pcap = e->u.sg.roff = 0;
    }
    if (e->kind == ML_FD_INOTIFY) {
        ml_watch_t *w = e->u.ino.watches, *t;
        while (w) {
            t = w->next;
            free(w->kids);
            free(w);
            w = t;
        }
        e->u.ino.watches = 0;
        free(e->u.ino.pending);
        e->u.ino.pending = 0;
        e->u.ino.plen = e->u.ino.pcap = e->u.ino.roff = 0;
    }
    e->used = 0;
    pthread_mutex_unlock(&e->mtx);
    pthread_mutex_destroy(&e->mtx);
    return 0;
}

off_t __ml_fd_lseek(int fd, off_t off, int whence) {
    ml_mfd_t *e = ml_mfd_find(fd);
    (void)off;
    (void)whence;
    if (!e) return (off_t)-2;
    errno = ESPIPE;
    return (off_t)-1;
}

int __ml_fd_getfl(int fd, int *flags) {
    ml_mfd_t *e = ml_mfd_find(fd);
    if (!e) return -2;
    *flags = O_RDWR | e->flags;
    return *flags;
}

int __ml_fd_setfl(int fd, int flags) {
    ml_mfd_t *e = ml_mfd_find(fd);
    if (!e) return -2;
    pthread_mutex_lock(&e->mtx);
    if (flags & O_NONBLOCK) e->flags |= O_NONBLOCK;
    else e->flags &= ~O_NONBLOCK;
    pthread_mutex_unlock(&e->mtx);
    return 0;
}

int __ml_fd_poll(int fd, short *revents) {
    ml_mfd_t *e = ml_mfd_find(fd);
    short rev = 0;
    if (!e) return -2;
    pthread_mutex_lock(&e->mtx);
    switch (e->kind) {
    case ML_FD_EVENT:
        if (e->u.ev.count > 0) rev |= POLLIN;
        rev |= POLLOUT; /* writes rarely block (64-bit counter) */
        break;
    case ML_FD_TIMER:
        if (e->u.tm.expirations > 0) rev |= POLLIN;
        break;
    case ML_FD_SIGNAL:
        if (e->u.sg.roff < e->u.sg.plen) rev |= POLLIN;
        break;
    case ML_FD_INOTIFY: {
        ml_watch_t *w;
        /* Run the real scan so readiness reflects actual changes;
         * produced events stay buffered for read(). */
        for (w = e->u.ino.watches; w; w = w->next) {
            if (w->mask == 0) continue;
            ml_ino_check(e, w);
        }
        if (e->u.ino.roff < e->u.ino.plen) rev |= POLLIN;
        break;
    }
    }
    pthread_mutex_unlock(&e->mtx);
    *revents = rev;
    return 0;
}

int __ml_fd_ioctl(int fd, unsigned req, void *arg) {
    ml_mfd_t *e = ml_mfd_find(fd);
    if (!e) return -2;
    if (req == FIONREAD) {
        int avail = 0;
        if (!arg) {
            errno = EFAULT;
            return -1;
        }
        pthread_mutex_lock(&e->mtx);
        switch (e->kind) {
        case ML_FD_EVENT:
            avail = e->u.ev.count > 0 ? (int)sizeof(uint64_t) : 0;
            break;
        case ML_FD_TIMER:
            avail = e->u.tm.expirations > 0 ? (int)sizeof(uint64_t) : 0;
            break;
        case ML_FD_SIGNAL:
            avail = (int)(e->u.sg.plen - e->u.sg.roff);
            break;
        case ML_FD_INOTIFY:
            avail = (int)(e->u.ino.plen - e->u.ino.roff);
            break;
        }
        pthread_mutex_unlock(&e->mtx);
        *(int *)arg = avail;
        return 0;
    }
    errno = ENOTTY;
    return -1;
}

#endif /* LIBC_SYSEVENT_DISPATCH_H */
