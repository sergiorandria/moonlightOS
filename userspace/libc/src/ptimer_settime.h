/*
 * ptimer_settime.h - timer arming, absolute time and old-value reporting.
 *
 * Verbatim split from ptimer.c; included only by ptimer.c in the
 * libc single-TU build. Not standalone: shares timer table and
 * manager helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTIMER_SETTIME_H
#define LIBC_PTIMER_SETTIME_H

int timer_settime(timer_t id, int flags, const struct itimerspec *newv,
                  struct itimerspec *oldv) {
    ml_timer_t *t;
    long long now;
    if (!newv || (flags & ~TIMER_ABSTIME)) {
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
    ml_tm_lock();
    t = ml_tm_lookup(id);
    if (!t) {
        ml_tm_unlock();
        errno = EINVAL;
        return -1;
    }
    now = ml_tm_now(t->clockid);
    if (now < 0) {
        ml_tm_unlock();
        return -1;
    }
    if (oldv) {
        *oldv = t->spec;
        if (t->armed) {
            long long left = (t->arm_ns + t->spec.it_value.tv_sec * 1000000000LL +
                              t->spec.it_value.tv_nsec) -
                             now;
            if (left < 0) left = 0;
            oldv->it_value.tv_sec = (time_t)(left / 1000000000LL);
            oldv->it_value.tv_nsec = (long)(left % 1000000000LL);
        } else {
            oldv->it_value.tv_sec = 0;
            oldv->it_value.tv_nsec = 0;
        }
    }
    t->spec = *newv;
    t->overruns = 0;
    if (flags & TIMER_ABSTIME) {
        long long abs_ns = newv->it_value.tv_sec * 1000000000LL +
                           newv->it_value.tv_nsec;
        long long rel = abs_ns - now;
        if (rel < 1) rel = 1;
        t->spec.it_value.tv_sec = (time_t)(rel / 1000000000LL);
        t->spec.it_value.tv_nsec = (long)(rel % 1000000000LL);
    }
    if (t->spec.it_value.tv_sec == 0 && t->spec.it_value.tv_nsec == 0) {
        t->armed = 0;
    } else {
        t->armed = 1;
        t->arm_ns = now;
    }
    ml_tm_unlock();
    ml_tm_ensure();
    return 0;
}

#endif /* LIBC_PTIMER_SETTIME_H */
