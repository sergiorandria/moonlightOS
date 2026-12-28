/*
 * sem_unnamed.h - unnamed semaphore lifecycle, waiting, posting and value access.
 *
 * Verbatim split from sem.c; included only by sem.c in the libc
 * single-TU build. Not standalone: shares semaphore validation and
 * named-semaphore registry defined in earlier unity headers.
 */
#ifndef LIBC_SEM_UNNAMED_H
#define LIBC_SEM_UNNAMED_H

int sem_init(sem_t *s, int pshared, unsigned value) {
    (void)pshared;
    if (!s || value > 32767) {
        errno = EINVAL;
        return -1;
    }
    s->count = (int)value;
    s->valid = 1;
    return 0;
}

int sem_destroy(sem_t *s) {
    if (!s || !s->valid) {
        errno = EINVAL;
        return -1;
    }
    s->valid = 0;
    return 0;
}

static int ml_sem_check(sem_t *s) {
    if (!s || !s->valid) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

int sem_wait(sem_t *s) {
    if (ml_sem_check(s) != 0) return -1;
    for (;;) {
        int v = __sync_fetch_and_add(&s->count, 0);
        if (v > 0 && __sync_bool_compare_and_swap(&s->count, v, v - 1))
            return 0;
        sched_yield();
    }
}

int sem_trywait(sem_t *s) {
    int v;
    if (ml_sem_check(s) != 0) return -1;
    v = __sync_fetch_and_add(&s->count, 0);
    if (v <= 0) {
        errno = EAGAIN;
        return -1;
    }
    if (!__sync_bool_compare_and_swap(&s->count, v, v - 1)) {
        errno = EAGAIN;
        return -1;
    }
    return 0;
}

int sem_timedwait(sem_t *s, const struct timespec *ts) {
    long long deadline, now;
    struct timespec cur;
    if (ml_sem_check(s) != 0) return -1;
    if (!ts || ts->tv_sec < 0 || ts->tv_nsec < 0 ||
        ts->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    clock_gettime(CLOCK_REALTIME, &cur);
    deadline =
        cur.tv_sec * 1000000000LL + cur.tv_nsec +
        ts->tv_sec * 1000000000LL + ts->tv_nsec;
    for (;;) {
        int v = __sync_fetch_and_add(&s->count, 0);
        if (v > 0 &&
            __sync_bool_compare_and_swap(&s->count, v, v - 1))
            return 0;
        clock_gettime(CLOCK_REALTIME, &cur);
        now = cur.tv_sec * 1000000000LL + cur.tv_nsec;
        if (now >= deadline) {
            errno = ETIMEDOUT;
            return -1;
        }
        sched_yield();
    }
}

int sem_post(sem_t *s) {
    if (ml_sem_check(s) != 0) return -1;
    if (s->count >= 32767) {
        errno = EOVERFLOW;
        return -1;
    }
    __sync_fetch_and_add(&s->count, 1);
    return 0;
}

int sem_getvalue(sem_t *s, int *v) {
    if (!s || !s->valid || !v) {
        errno = EINVAL;
        return -1;
    }
    *v = s->count;
    return 0;
}

#endif /* LIBC_SEM_UNNAMED_H */
