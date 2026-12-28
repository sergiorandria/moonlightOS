/*
 * ptimer_state.h - timer table, lock, clock reads and lookup.
 *
 * Verbatim split from ptimer.c; included only by ptimer.c in the
 * libc single-TU build. Not standalone: shares timer table and
 * manager helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTIMER_STATE_H
#define LIBC_PTIMER_STATE_H

#define ML_TIMER_MAX 16

typedef struct {
    int used;
    timer_t id;
    int clockid;
    struct sigevent ev;
    struct itimerspec spec;
    long long arm_ns;
    int armed;
    unsigned overruns;
    int firing;
} ml_timer_t;

static ml_timer_t ml_timers[ML_TIMER_MAX];
static int ml_timer_lock = 0;
static int ml_timer_next = 1;
static int ml_timer_thread_on = 0;

static void ml_tm_lock(void) {
    while (__sync_lock_test_and_set(&ml_timer_lock, 1)) {
    }
}

static void ml_tm_unlock(void) { __sync_lock_release(&ml_timer_lock); }

static long long ml_tm_now(int clockid) {
    struct timespec ts;
    if (clock_gettime(clockid, &ts) != 0) return -1;
    return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static ml_timer_t *ml_tm_lookup(timer_t id) {
    int i;
    for (i = 0; i < ML_TIMER_MAX; i++)
        if (ml_timers[i].used && ml_timers[i].id == id) return &ml_timers[i];
    return 0;
}

#endif /* LIBC_PTIMER_STATE_H */
