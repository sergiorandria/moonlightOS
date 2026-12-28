/*
 * ptimer_create.h - timer_create allocation and validation.
 *
 * Verbatim split from ptimer.c; included only by ptimer.c in the
 * libc single-TU build. Not standalone: shares timer table and
 * manager helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTIMER_CREATE_H
#define LIBC_PTIMER_CREATE_H

int timer_create(int clockid, struct sigevent *ev, timer_t *id) {
    int i;
    if (clockid != CLOCK_REALTIME && clockid != CLOCK_MONOTONIC &&
        clockid != CLOCK_BOOTTIME && clockid != CLOCK_PROCESS_CPUTIME_ID) {
        errno = EINVAL;
        return -1;
    }
    if (!id) {
        errno = EINVAL;
        return -1;
    }
    if (ev && ev->sigev_notify != SIGEV_NONE &&
        ev->sigev_notify != SIGEV_SIGNAL &&
        ev->sigev_notify != SIGEV_THREAD) {
        errno = EINVAL;
        return -1;
    }
    ml_tm_lock();
    for (i = 0; i < ML_TIMER_MAX; i++) {
        if (!ml_timers[i].used) {
            memset(&ml_timers[i], 0, sizeof(ml_timers[i]));
            ml_timers[i].used = 1;
            ml_timers[i].id = ml_timer_next++;
            ml_timers[i].clockid = clockid;
            if (ev) ml_timers[i].ev = *ev;
            else ml_timers[i].ev.sigev_notify = SIGEV_SIGNAL;
            if (!ev) ml_timers[i].ev.sigev_signo = SIGALRM;
            *id = ml_timers[i].id;
            ml_tm_unlock();
            ml_tm_ensure();
            return 0;
        }
    }
    ml_tm_unlock();
    errno = EAGAIN;
    return -1;
}

#endif /* LIBC_PTIMER_CREATE_H */
