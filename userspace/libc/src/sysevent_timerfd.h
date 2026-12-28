/*
 * sysevent_timerfd.h - timerfd manager thread and timer operations.
 *
 * Verbatim split from sysevent.c; included only by sysevent.c in the libc
 * single-TU build. Not standalone: shares managed-fd table helpers and
 * lock functions defined in earlier unity headers.
 */
#ifndef LIBC_SYSEVENT_TIMERFD_H
#define LIBC_SYSEVENT_TIMERFD_H

/* ================= timerfd ================= */

static void *ml_timer_thread(void *arg) {
    ml_mfd_t *e = arg;
    for (;;) {
        struct itimerspec sp;
        struct timespec now, req;
        long long now_ns, end_ns;
        pthread_mutex_lock(&e->mtx);
        if (e->u.tm.stop) {
            pthread_mutex_unlock(&e->mtx);
            return 0;
        }
        sp = e->u.tm.spec;
        pthread_mutex_unlock(&e->mtx);
        if (sp.it_value.tv_sec == 0 && sp.it_value.tv_nsec == 0) return 0;
        clock_gettime(e->u.tm.clockid, &now);
        now_ns = now.tv_sec * 1000000000LL + now.tv_nsec;
        end_ns = now_ns + sp.it_value.tv_sec * 1000000000LL +
                 sp.it_value.tv_nsec;
        req.tv_sec = sp.it_value.tv_sec;
        req.tv_nsec = sp.it_value.tv_nsec;
        clock_nanosleep(e->u.tm.clockid, 0, &req, 0);
        pthread_mutex_lock(&e->mtx);
        if (e->u.tm.stop) {
            pthread_mutex_unlock(&e->mtx);
            return 0;
        }
        e->u.tm.expirations++;
        if (sp.it_interval.tv_sec == 0 && sp.it_interval.tv_nsec == 0) {
            e->u.tm.spec.it_value.tv_sec = 0;
            e->u.tm.spec.it_value.tv_nsec = 0;
            e->u.tm.armed = 0;
            pthread_mutex_unlock(&e->mtx);
            return 0;
        }
        e->u.tm.spec.it_value = sp.it_interval;
        (void)end_ns;
        pthread_mutex_unlock(&e->mtx);
    }
}

int timerfd_create(int clockid, int flags) {
    ml_mfd_t *e;
    if (clockid != CLOCK_REALTIME && clockid != CLOCK_MONOTONIC &&
        clockid != CLOCK_BOOTTIME) {
        errno = EINVAL;
        return -1;
    }
    if (flags & ~(TFD_CLOEXEC | TFD_NONBLOCK)) {
        errno = EINVAL;
        return -1;
    }
    e = ml_mfd_alloc(ML_FD_TIMER);
    if (!e) return -1;
    e->u.tm.clockid = clockid;
    if (flags & TFD_NONBLOCK) e->flags |= O_NONBLOCK;
    if (flags & TFD_CLOEXEC) e->flags |= O_CLOEXEC;
    return e->fd;
}

static ml_mfd_t *ml_timer_lookup(int fd) {
    ml_mfd_t *e = ml_mfd_find(fd);
    if (!e || e->kind != ML_FD_TIMER) {
        errno = EINVAL;
        return 0;
    }
    return e;
}

int timerfd_settime(int fd, int flags, const struct itimerspec *newv,
                    struct itimerspec *oldv) {
    ml_mfd_t *e = ml_timer_lookup(fd);
    if (!e) return -1;
    if (!newv) {
        errno = EINVAL;
        return -1;
    }
    if (flags & ~(TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET)) {
        errno = EINVAL;
        return -1;
    }
    if (newv->it_value.tv_nsec < 0 || newv->it_value.tv_nsec >= 1000000000L ||
        newv->it_interval.tv_nsec < 0 ||
        newv->it_interval.tv_nsec >= 1000000000L ||
        newv->it_value.tv_sec < 0 || newv->it_interval.tv_sec < 0) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&e->mtx);
    if (oldv) {
        struct timespec now;
        *oldv = e->u.tm.spec;
        if (e->u.tm.armed) {
            /* Remaining time against the arm point. */
            clock_gettime(e->u.tm.clockid, &now);
            {
                long long elapsed =
                    (now.tv_sec * 1000000000LL + now.tv_nsec) -
                    e->u.tm.arm_ns;
                long long value =
                    e->u.tm.spec.it_value.tv_sec * 1000000000LL +
                    e->u.tm.spec.it_value.tv_nsec;
                long long left = value - elapsed;
                if (left < 0) left = 0;
                oldv->it_value.tv_sec = (time_t)(left / 1000000000LL);
                oldv->it_value.tv_nsec = (long)(left % 1000000000LL);
            }
        } else {
            oldv->it_value.tv_sec = 0;
            oldv->it_value.tv_nsec = 0;
        }
    }
    /* Stop any running manager (joinable: always reaped here). */
    if (e->u.tm.started && !e->u.tm.joined) {
        e->u.tm.stop = 1;
        pthread_mutex_unlock(&e->mtx);
        pthread_join(e->u.tm.thread, 0);
        pthread_mutex_lock(&e->mtx);
        e->u.tm.stop = 0;
        e->u.tm.joined = 1;
        e->u.tm.armed = 0;
    }
    e->u.tm.spec = *newv;
    if (flags & TFD_TIMER_ABSTIME) {
        /* Convert absolute -> relative against the timer clock. */
        struct timespec now;
        long long left;
        clock_gettime(e->u.tm.clockid, &now);
        left = (newv->it_value.tv_sec - now.tv_sec) * 1000000000LL +
               (newv->it_value.tv_nsec - now.tv_nsec);
        if (left < 0) left = 0;
        if (left == 0) left = 1; /* already passed: fire at once */
        e->u.tm.spec.it_value.tv_sec = (time_t)(left / 1000000000LL);
        e->u.tm.spec.it_value.tv_nsec = (long)(left % 1000000000LL);
    }
    if (e->u.tm.spec.it_value.tv_sec == 0 &&
        e->u.tm.spec.it_value.tv_nsec == 0) {
        /* Disarm. */
        pthread_mutex_unlock(&e->mtx);
        return 0;
    }
    e->u.tm.armed = 1;
    e->u.tm.joined = 0;
    e->u.tm.started = 1;
    {
        struct timespec now;
        clock_gettime(e->u.tm.clockid, &now);
        e->u.tm.arm_ns = now.tv_sec * 1000000000LL + now.tv_nsec;
    }
    pthread_mutex_unlock(&e->mtx);
    {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        if (pthread_create(&t, &a, ml_timer_thread, e) != 0) {
            pthread_attr_destroy(&a);
            pthread_mutex_lock(&e->mtx);
            e->u.tm.armed = 0;
            e->u.tm.started = 0;
            pthread_mutex_unlock(&e->mtx);
            errno = EAGAIN;
            return -1;
        }
        pthread_attr_destroy(&a);
        pthread_mutex_lock(&e->mtx);
        e->u.tm.thread = t;
        pthread_mutex_unlock(&e->mtx);
    }
    return 0;
}

int timerfd_gettime(int fd, struct itimerspec *cur) {
    ml_mfd_t *e = ml_timer_lookup(fd);
    if (!e) return -1;
    if (!cur) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&e->mtx);
    *cur = e->u.tm.spec;
    if (!e->u.tm.armed) {
        cur->it_value.tv_sec = 0;
        cur->it_value.tv_nsec = 0;
    }
    pthread_mutex_unlock(&e->mtx);
    return 0;
}

static ssize_t ml_timer_read(ml_mfd_t *e, void *buf, size_t n) {
    uint64_t v;
    if (n < sizeof(v)) {
        errno = EINVAL;
        return -1;
    }
    for (;;) {
        pthread_mutex_lock(&e->mtx);
        if (e->u.tm.expirations > 0) {
            v = e->u.tm.expirations;
            e->u.tm.expirations = 0;
            pthread_mutex_unlock(&e->mtx);
            memcpy(buf, &v, sizeof(v));
            return sizeof(v);
        }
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
    }
}


#endif /* LIBC_SYSEVENT_TIMERFD_H */
