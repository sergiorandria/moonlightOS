/*
 * timer_now.h - mtime reads and host time advancement.
 *
 * Verbatim split from timer.c; included only by timer.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * slice and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_TIMER_NOW_H
#define DRIVERS_TIMER_NOW_H

/* Current time (mtime ticks). */
uint64_t timer_now(void) {
    if (!t_regs) return 0;
#if !defined(__riscv)
    /* Host model: mtime advances only via timer_sim_advance. */
    uint64_t v = host_mtime;
    t_wr64(CLINT_MTIME_OFF, v);
#else
    uint64_t v = t_rd64(CLINT_MTIME_OFF);
#endif
    t_st.last_now = v;
    return v;
}

/* Test hook: advance the software mtime by dt ticks. */
void timer_sim_advance(uint64_t dt) {
#if !defined(__riscv)
    host_mtime += dt;
    t_wr64(CLINT_MTIME_OFF, host_mtime);
#else
    (void)dt;
#endif
}

#endif /* DRIVERS_TIMER_NOW_H */
