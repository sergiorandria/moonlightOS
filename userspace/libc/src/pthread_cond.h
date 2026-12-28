/*
 * pthread_cond.h - condition variables and condition attributes.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_COND_H
#define LIBC_PTHREAD_COND_H

/* ---- condition variables (generation counter + yield wait) ---- */

int pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *a) {
    if (!c) {
        errno = EINVAL;
        return EINVAL;
    }
    c->lock = 0;
    c->clocked = 0;
    c->clock = a ? a->clock : CLOCK_REALTIME;
    return 0;
}

int pthread_cond_destroy(pthread_cond_t *c) {
    if (!c) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
    int gen;
    if (!c || !m) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&c->lock);
    gen = c->clocked;
    ml_spin_unlock(&c->lock);
    pthread_mutex_unlock(m);
    while (__sync_fetch_and_add(&c->clocked, 0) == gen) sched_yield();
    pthread_mutex_lock(m);
    return 0;
}

int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m,
                           const struct timespec *ts) {
    int gen;
    long long deadline;
    int clock;
    if (!c || !m || !ts) {
        errno = EINVAL;
        return EINVAL;
    }
    deadline = ts->tv_sec * 1000000000LL + ts->tv_nsec;
    clock = c->clock ? c->clock : CLOCK_REALTIME;
    ml_spin_lock(&c->lock);
    gen = c->clocked;
    ml_spin_unlock(&c->lock);
    pthread_mutex_unlock(m);
    for (;;) {
        struct timespec now;
        long long left;
        if (__sync_fetch_and_add(&c->clocked, 0) != gen) break;
        clock_gettime(clock, &now);
        left = deadline - (now.tv_sec * 1000000000LL + now.tv_nsec);
        if (left <= 0) {
            pthread_mutex_lock(m);
            return ETIMEDOUT;
        }
        sched_yield();
    }
    pthread_mutex_lock(m);
    return 0;
}

int pthread_cond_signal(pthread_cond_t *c) {
    if (!c) {
        errno = EINVAL;
        return EINVAL;
    }
    __sync_fetch_and_add(&c->clocked, 1);
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t *c) {
    return pthread_cond_signal(c);
}

int pthread_condattr_init(pthread_condattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->pshared = PTHREAD_PROCESS_PRIVATE;
    a->clock = CLOCK_REALTIME;
    return 0;
}

int pthread_condattr_destroy(pthread_condattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_condattr_setclock(pthread_condattr_t *a, int clock) {
    if (!a || (clock != CLOCK_REALTIME && clock != CLOCK_MONOTONIC)) {
        errno = EINVAL;
        return EINVAL;
    }
    a->clock = clock;
    return 0;
}

int pthread_condattr_getclock(const pthread_condattr_t *a, int *clock) {
    if (!a || !clock) {
        errno = EINVAL;
        return EINVAL;
    }
    *clock = a->clock;
    return 0;
}

int pthread_condattr_setpshared(pthread_condattr_t *a, int s) {
    if (!a || (s != PTHREAD_PROCESS_PRIVATE && s != PTHREAD_PROCESS_SHARED)) {
        errno = EINVAL;
        return EINVAL;
    }
    a->pshared = s;
    return 0;
}

int pthread_condattr_getpshared(const pthread_condattr_t *a, int *s) {
    if (!a || !s) {
        errno = EINVAL;
        return EINVAL;
    }
    *s = a->pshared;
    return 0;
}


#endif /* LIBC_PTHREAD_COND_H */
