/*
 * ptimer_manager.h - expiry firing, manager thread and lazy start.
 *
 * Verbatim split from ptimer.c; included only by ptimer.c in the
 * libc single-TU build. Not standalone: shares timer table and
 * manager helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTIMER_MANAGER_H
#define LIBC_PTIMER_MANAGER_H

static void ml_tm_fire(ml_timer_t *t) {
    if (t->ev.sigev_notify == SIGEV_THREAD &&
        t->ev.sigev_notify_function) {
        pthread_t th;
        pthread_attr_t a;
        union sigval v = t->ev.sigev_value;
        void (*fn)(union sigval) = t->ev.sigev_notify_function;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        /* Deliberate bit-preserving adaptation (see aio.c). */
        if (pthread_create(&th, &a, (void *(*)(void *))(uintptr_t)fn,
                           v.sival_ptr) != 0)
            fn(v); /* birth failed: run inline, still delivers */
        pthread_attr_destroy(&a);
    } else if (t->ev.sigev_notify == SIGEV_SIGNAL) {
        raise(t->ev.sigev_signo);
    }
}

static void *ml_tm_manager(void *arg) {
    (void)arg;
    for (;;) {
        int i, alive = 0;
        struct timespec sl = {0, 1000000L};
        nanosleep(&sl, 0);
        ml_tm_lock();
        for (i = 0; i < ML_TIMER_MAX; i++) {
            ml_timer_t *t = &ml_timers[i];
            long long now, end;
            if (!t->used || !t->armed) continue;
            alive = 1;
            now = ml_tm_now(t->clockid);
            if (now < 0) continue;
            end = t->arm_ns + t->spec.it_value.tv_sec * 1000000000LL +
                  t->spec.it_value.tv_nsec;
            if (now < end) continue;
            /* Expired. */
            if (t->firing) {
                t->overruns++;
            } else {
                t->firing = 1;
            }
            if (t->spec.it_interval.tv_sec == 0 &&
                t->spec.it_interval.tv_nsec == 0) {
                t->armed = 0;
            } else {
                t->arm_ns = now;
                t->spec.it_value = t->spec.it_interval;
            }
            ml_tm_unlock();
            ml_tm_fire(t);
            ml_tm_lock();
            t->firing = 0;
        }
        (void)alive;
        ml_tm_unlock();
    }
    return 0;
}

static void ml_tm_ensure(void) {
    if (ml_timer_thread_on) return;
    {
        pthread_t th;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&th, &a, ml_tm_manager, 0) == 0)
            ml_timer_thread_on = 1;
        pthread_attr_destroy(&a);
    }
}

#endif /* LIBC_PTIMER_MANAGER_H */
