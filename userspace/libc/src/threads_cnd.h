/*
 * threads_cnd.h - C11 condition-variable operations.
 *
 * Verbatim split from threads.c; included only by threads.c in the
 * libc single-TU build. Not standalone: shares C11 thread types and
 * trampoline state defined in earlier unity headers.
 */
#ifndef LIBC_THREADS_CND_H
#define LIBC_THREADS_CND_H

int cnd_init(cnd_t *c) {
    if (!c) return thrd_error;
    return pthread_cond_init((pthread_cond_t *)c, 0) == 0 ? thrd_success
                                                          : thrd_error;
}

void cnd_destroy(cnd_t *c) {
    if (c) pthread_cond_destroy((pthread_cond_t *)c);
}

int cnd_signal(cnd_t *c) {
    if (!c) return thrd_error;
    return pthread_cond_signal((pthread_cond_t *)c) == 0 ? thrd_success
                                                         : thrd_error;
}

int cnd_broadcast(cnd_t *c) {
    if (!c) return thrd_error;
    return pthread_cond_broadcast((pthread_cond_t *)c) == 0 ? thrd_success
                                                            : thrd_error;
}

int cnd_wait(cnd_t *c, mtx_t *m) {
    if (!c || !m) return thrd_error;
    return pthread_cond_wait((pthread_cond_t *)c, (pthread_mutex_t *)m) == 0
               ? thrd_success
               : thrd_error;
}

int cnd_timedwait(cnd_t *c, mtx_t *m, const struct timespec *ts) {
    int r;
    if (!c || !m || !ts) return thrd_error;
    r = pthread_cond_timedwait((pthread_cond_t *)c, (pthread_mutex_t *)m,
                               ts);
    if (r == 0) return thrd_success;
    if (r == ETIMEDOUT) return thrd_timedout;
    return thrd_error;
}

#endif /* LIBC_THREADS_CND_H */
