/*
 * threads_thrd.h - C11 thread creation, identity, sleep, detach and join.
 *
 * Verbatim split from threads.c; included only by threads.c in the
 * libc single-TU build. Not standalone: shares C11 thread types and
 * trampoline state defined in earlier unity headers.
 */
#ifndef LIBC_THREADS_THRD_H
#define LIBC_THREADS_THRD_H

int thrd_create(thrd_t *t, thrd_start_t fn, void *arg) {
    ml_thrd_pack_t *p;
    pthread_t pt;
    int r;
    if (!t || !fn) return thrd_error;
    p = malloc(sizeof(*p));
    if (!p) return thrd_nomem;
    p->fn = fn;
    p->arg = arg;
    p->code = 0;
    p->done = 0;
    r = pthread_create(&pt, 0, ml_thrd_entry, p);
    if (r != 0) {
        free(p);
        return r == EAGAIN ? thrd_nomem : thrd_error;
    }
    *t = (thrd_t)pt;
    return thrd_success;
}

int thrd_equal(thrd_t a, thrd_t b) { return pthread_equal((pthread_t)a, (pthread_t)b); }

thrd_t thrd_current(void) { return (thrd_t)pthread_self(); }

int thrd_sleep(const struct timespec *dur, struct timespec *rem) {
    if (!dur || dur->tv_sec < 0 || dur->tv_nsec < 0 ||
        dur->tv_nsec >= 1000000000L) {
        return -1;
    }
    return nanosleep(dur, rem);
}

void thrd_yield(void) { sched_yield(); }

void thrd_exit(int code) { pthread_exit((void *)(intptr_t)code); }

int thrd_detach(thrd_t t) {
    return pthread_detach((pthread_t)t) == 0 ? thrd_success : thrd_error;
}

int thrd_join(thrd_t t, int *code) {
    void *ret = 0;
    ml_thrd_pack_t *p = 0;
    int r;
    /* NOTE: the pack leaks until join; detached threads intentionally
     * leak the small pack (bump arena has no reclaim either). */
    r = pthread_join((pthread_t)t, &ret);
    if (r != 0) return thrd_error;
    (void)p;
    if (code) *code = (int)(intptr_t)ret;
    return thrd_success;
}

#endif /* LIBC_THREADS_THRD_H */
