/*
 * threads_mtx.h - C11 mutex initialization and locking operations.
 *
 * Verbatim split from threads.c; included only by threads.c in the
 * libc single-TU build. Not standalone: shares C11 thread types and
 * trampoline state defined in earlier unity headers.
 */
#ifndef LIBC_THREADS_MTX_H
#define LIBC_THREADS_MTX_H

int mtx_init(mtx_t *m, int type) {
    pthread_mutexattr_t a;
    if (!m) return thrd_error;
    if (type != mtx_plain && type != (mtx_plain | mtx_timed) &&
        type != mtx_recursive && type != (mtx_recursive | mtx_timed) &&
        type != mtx_timed)
        return thrd_error;
    if (type & mtx_recursive) {
        pthread_mutexattr_init(&a);
        pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
        m->lock = 0;
        m->kind = 1;
        (void)a;
        return pthread_mutex_init((pthread_mutex_t *)m, 0) == 0
                   ? thrd_success
                   : thrd_error;
    }
    m->kind = 0;
    return pthread_mutex_init((pthread_mutex_t *)m, 0) == 0 ? thrd_success
                                                            : thrd_error;
}

void mtx_destroy(mtx_t *m) {
    if (m) pthread_mutex_destroy((pthread_mutex_t *)m);
}

int mtx_lock(mtx_t *m) {
    if (!m) return thrd_error;
    return pthread_mutex_lock((pthread_mutex_t *)m) == 0 ? thrd_success
                                                         : thrd_error;
}

int mtx_timedlock(mtx_t *m, const struct timespec *ts) {
    struct timespec now;
    if (!m || !ts) return thrd_error;
    for (;;) {
        if (pthread_mutex_trylock((pthread_mutex_t *)m) == 0)
            return thrd_success;
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec > ts->tv_sec ||
            (now.tv_sec == ts->tv_sec && now.tv_nsec >= ts->tv_nsec))
            return thrd_timedout;
        sched_yield();
    }
}

int mtx_trylock(mtx_t *m) {
    int r;
    if (!m) return thrd_error;
    r = pthread_mutex_trylock((pthread_mutex_t *)m);
    if (r == 0) return thrd_success;
    if (r == EBUSY) return thrd_busy;
    return thrd_error;
}

int mtx_unlock(mtx_t *m) {
    if (!m) return thrd_error;
    return pthread_mutex_unlock((pthread_mutex_t *)m) == 0 ? thrd_success
                                                           : thrd_error;
}

#endif /* LIBC_THREADS_MTX_H */
