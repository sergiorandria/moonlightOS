/*
 * sysevent_eventfd.h - eventfd counter and wakeup operations.
 *
 * Verbatim split from sysevent.c; included only by sysevent.c in the libc
 * single-TU build. Not standalone: shares managed-fd table helpers and
 * lock functions defined in earlier unity headers.
 */
#ifndef LIBC_SYSEVENT_EVENTFD_H
#define LIBC_SYSEVENT_EVENTFD_H

/* ================= eventfd ================= */

int eventfd(unsigned initval, int flags) {
    ml_mfd_t *e;
    if (flags & ~(EFD_SEMAPHORE | EFD_CLOEXEC | EFD_NONBLOCK)) {
        errno = EINVAL;
        return -1;
    }
    e = ml_mfd_alloc(ML_FD_EVENT);
    if (!e) return -1;
    e->u.ev.count = initval;
    e->u.ev.sem = (flags & EFD_SEMAPHORE) != 0;
    if (flags & EFD_NONBLOCK) e->flags |= O_NONBLOCK;
    if (flags & EFD_CLOEXEC) e->flags |= O_CLOEXEC;
    return e->fd;
}

static ssize_t ml_event_read(ml_mfd_t *e, void *buf, size_t n) {
    eventfd_t v;
    if (n < sizeof(v)) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&e->mtx);
    while (e->u.ev.count == 0) {
        if (ml_nonblock(e)) {
            pthread_mutex_unlock(&e->mtx);
            errno = EAGAIN;
            return -1;
        }
        pthread_mutex_unlock(&e->mtx);
        {
            struct timespec sl = {0, 2000000L};
            nanosleep(&sl, 0);
        }
        pthread_mutex_lock(&e->mtx);
    }
    if (e->u.ev.sem) {
        v = 1;
        e->u.ev.count--;
    } else {
        v = e->u.ev.count;
        e->u.ev.count = 0;
    }
    pthread_mutex_unlock(&e->mtx);
    memcpy(buf, &v, sizeof(v));
    return sizeof(v);
}

static ssize_t ml_event_write(ml_mfd_t *e, const void *buf, size_t n) {
    eventfd_t v;
    if (n < sizeof(v)) {
        errno = EINVAL;
        return -1;
    }
    memcpy(&v, buf, sizeof(v));
    if (v == 0xFFFFFFFFFFFFFFFFull) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&e->mtx);
    while (e->u.ev.count + v < e->u.ev.count) { /* overflow */
        if (ml_nonblock(e)) {
            pthread_mutex_unlock(&e->mtx);
            errno = EAGAIN;
            return -1;
        }
        pthread_mutex_unlock(&e->mtx);
        {
            struct timespec sl = {0, 2000000L};
            nanosleep(&sl, 0);
        }
        pthread_mutex_lock(&e->mtx);
    }
    e->u.ev.count += v;
    pthread_mutex_unlock(&e->mtx);
    return sizeof(v);
}

int eventfd_read(int fd, eventfd_t *val) {
    eventfd_t v;
    ssize_t r;
    if (!val) {
        errno = EINVAL;
        return -1;
    }
    r = read(fd, &v, sizeof(v));
    if (r != (ssize_t)sizeof(v)) return -1;
    *val = v;
    return 0;
}

int eventfd_write(int fd, eventfd_t val) {
    ssize_t r = write(fd, &val, sizeof(val));
    return r == (ssize_t)sizeof(val) ? 0 : -1;
}


#endif /* LIBC_SYSEVENT_EVENTFD_H */
