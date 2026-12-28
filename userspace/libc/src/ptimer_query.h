/*
 * ptimer_query.h - timer_gettime, overrun reporting and deletion.
 *
 * Verbatim split from ptimer.c; included only by ptimer.c in the
 * libc single-TU build. Not standalone: shares timer table and
 * manager helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTIMER_QUERY_H
#define LIBC_PTIMER_QUERY_H

int timer_gettime(timer_t id, struct itimerspec *cur) {
    ml_timer_t *t;
    long long now;
    if (!cur) {
        errno = EINVAL;
        return -1;
    }
    ml_tm_lock();
    t = ml_tm_lookup(id);
    if (!t) {
        ml_tm_unlock();
        errno = EINVAL;
        return -1;
    }
    *cur = t->spec;
    if (!t->armed) {
        cur->it_value.tv_sec = 0;
        cur->it_value.tv_nsec = 0;
        ml_tm_unlock();
        return 0;
    }
    now = ml_tm_now(t->clockid);
    {
        long long left =
            (t->arm_ns + t->spec.it_value.tv_sec * 1000000000LL +
             t->spec.it_value.tv_nsec) -
            now;
        if (left < 0) left = 0;
        cur->it_value.tv_sec = (time_t)(left / 1000000000LL);
        cur->it_value.tv_nsec = (long)(left % 1000000000LL);
    }
    ml_tm_unlock();
    return 0;
}

int timer_getoverrun(timer_t id) {
    ml_timer_t *t;
    unsigned o;
    ml_tm_lock();
    t = ml_tm_lookup(id);
    if (!t) {
        ml_tm_unlock();
        errno = EINVAL;
        return -1;
    }
    o = t->overruns > 99 ? 99 : t->overruns;
    ml_tm_unlock();
    return (int)o;
}

int timer_delete(timer_t id) {
    ml_timer_t *t;
    ml_tm_lock();
    t = ml_tm_lookup(id);
    if (!t) {
        ml_tm_unlock();
        errno = EINVAL;
        return -1;
    }
    memset(t, 0, sizeof(*t));
    ml_tm_unlock();
    return 0;
}

#endif /* LIBC_PTIMER_QUERY_H */
