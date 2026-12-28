/*
 * time_itimer.h - interval timers and ualarm.
 *
 * Verbatim split from time.c; included only by time.c in the libc
 * single-TU build. Not standalone: shares civil-date helpers and
 * syscall wrappers defined in earlier unity headers.
 */
#ifndef LIBC_TIME_ITIMER_H
#define LIBC_TIME_ITIMER_H

/* ---- interval timers: deadlines checked at yield boundaries ---- */

static long long ml_itimer_deadline[3] = {-1, -1, -1};
static long long ml_itimer_interval[3] = {0, 0, 0};

static long long ml_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
    return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* Raised from sched_yield (see unistd.c): fires expired timers. */
void __ml_itimer_check(void) {
    long long now = ml_now_ns();
    int i;
    if (now < 0) return;
    for (i = 0; i < 3; i++) {
        if (ml_itimer_deadline[i] < 0) continue;
        if (now < ml_itimer_deadline[i]) continue;
        if (i == 0) raise(14); /* SIGALRM */
        else if (i == 1) raise(26); /* SIGVTALRM */
        else raise(27); /* SIGPROF */
        if (ml_itimer_interval[i] > 0)
            ml_itimer_deadline[i] = now + ml_itimer_interval[i];
        else ml_itimer_deadline[i] = -1;
    }
}

int setitimer(int which, const void *newv, void *oldv) {
    const struct itimerval *n = newv;
    struct itimerval *o = oldv;
    long long now;
    if (which < 0 || which > 2) {
        errno = EINVAL;
        return -1;
    }
    now = ml_now_ns();
    if (now < 0) return -1;
    if (o) {
        long long left = ml_itimer_deadline[which] - now;
        if (ml_itimer_deadline[which] < 0) left = 0;
        if (left < 0) left = 0;
        o->it_value.tv_sec = left / 1000000000LL;
        o->it_value.tv_usec = (left % 1000000000LL) / 1000;
        o->it_interval.tv_sec = ml_itimer_interval[which] / 1000000000LL;
        o->it_interval.tv_usec =
            (ml_itimer_interval[which] % 1000000000LL) / 1000;
    }
    if (n) {
        long long v =
            n->it_value.tv_sec * 1000000000LL + n->it_value.tv_usec * 1000LL;
        long long iv = n->it_interval.tv_sec * 1000000000LL +
                       n->it_interval.tv_usec * 1000LL;
        if (n->it_value.tv_sec < 0 || n->it_value.tv_usec < 0 ||
            n->it_value.tv_usec >= 1000000 ||
            n->it_interval.tv_sec < 0 || n->it_interval.tv_usec < 0 ||
            n->it_interval.tv_usec >= 1000000) {
            errno = EINVAL;
            return -1;
        }
        ml_itimer_interval[which] = iv;
        ml_itimer_deadline[which] = v <= 0 ? -1 : now + v;
    }
    return 0;
}

int getitimer(int which, void *cur) {
    return setitimer(which, 0, cur);
}

unsigned ualarm(unsigned us, unsigned interval) {
    struct itimerval n, o;
    n.it_value.tv_sec = (long)(us / 1000000u);
    n.it_value.tv_usec = (long)(us % 1000000u);
    n.it_interval.tv_sec = (long)(interval / 1000000u);
    n.it_interval.tv_usec = (long)(interval % 1000000u);
    if (setitimer(0, &n, &o) != 0) return 0;
    return (unsigned)(o.it_value.tv_sec * 1000000L + o.it_value.tv_usec);
}


#endif /* LIBC_TIME_ITIMER_H */
