/*
 * pthread_sync_ext.h - rwlock timed locks and rwlock/barrier attributes.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_SYNC_EXT_H
#define LIBC_PTHREAD_SYNC_EXT_H

/* ---- rwlock timed locks + attributes ---- */

int pthread_rwlock_timedrdlock(pthread_rwlock_t *r,
                               const struct timespec *ts) {
    long long deadline;
    if (!r || !ts || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return EINVAL;
    }
    deadline = ts->tv_sec * 1000000000LL + ts->tv_nsec;
    for (;;) {
        struct timespec now;
        ml_spin_lock(&r->lock);
        if (!r->writer) {
            r->readers++;
            ml_spin_unlock(&r->lock);
            return 0;
        }
        ml_spin_unlock(&r->lock);
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec * 1000000000LL + now.tv_nsec >= deadline)
            return ETIMEDOUT;
        sched_yield();
    }
}

int pthread_rwlock_timedwrlock(pthread_rwlock_t *r,
                               const struct timespec *ts) {
    long long deadline;
    if (!r || !ts || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return EINVAL;
    }
    deadline = ts->tv_sec * 1000000000LL + ts->tv_nsec;
    for (;;) {
        struct timespec now;
        ml_spin_lock(&r->lock);
        if (!r->writer && r->readers == 0) {
            r->writer = 1;
            ml_spin_unlock(&r->lock);
            return 0;
        }
        ml_spin_unlock(&r->lock);
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec * 1000000000LL + now.tv_nsec >= deadline)
            return ETIMEDOUT;
        sched_yield();
    }
}

int pthread_rwlockattr_init(pthread_rwlockattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->pshared = PTHREAD_PROCESS_PRIVATE;
    return 0;
}

int pthread_rwlockattr_destroy(pthread_rwlockattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_rwlockattr_setpshared(pthread_rwlockattr_t *a, int s) {
    if (!a || (s != PTHREAD_PROCESS_PRIVATE && s != PTHREAD_PROCESS_SHARED)) {
        errno = EINVAL;
        return EINVAL;
    }
    a->pshared = s;
    return 0;
}

int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t *a, int *s) {
    if (!a || !s) {
        errno = EINVAL;
        return EINVAL;
    }
    *s = a->pshared;
    return 0;
}

/* ---- barrier attributes ---- */

int pthread_barrierattr_init(pthread_barrierattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->pshared = PTHREAD_PROCESS_PRIVATE;
    return 0;
}

int pthread_barrierattr_destroy(pthread_barrierattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_barrierattr_setpshared(pthread_barrierattr_t *a, int s) {
    if (!a || (s != PTHREAD_PROCESS_PRIVATE && s != PTHREAD_PROCESS_SHARED)) {
        errno = EINVAL;
        return EINVAL;
    }
    a->pshared = s;
    return 0;
}

int pthread_barrierattr_getpshared(const pthread_barrierattr_t *a, int *s) {
    if (!a || !s) {
        errno = EINVAL;
        return EINVAL;
    }
    *s = a->pshared;
    return 0;
}


#endif /* LIBC_PTHREAD_SYNC_EXT_H */
