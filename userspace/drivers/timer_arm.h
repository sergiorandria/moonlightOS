/*
 * timer_arm.h - slice arming and pending test.
 *
 * Verbatim split from timer.c; included only by timer.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * slice and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_TIMER_ARM_H
#define DRIVERS_TIMER_ARM_H

/* Arm the next slice `slice` ticks ahead of now. */
void timer_arm(uint64_t slice) {
    if (!t_regs || slice == 0) return;
    t_slice = slice;
    uint64_t now = timer_now();
    uint64_t deadline = slice > UINT64_MAX - now ? UINT64_MAX : now + slice;
    t_wr64(CLINT_MTIMECMP0, deadline);
    t_st.slices++;
    t_st.rearms++;
}

/* True when the compare has fired (mtime >= mtimecmp). */
bool timer_pending(void) {
    if (!t_regs) return false;
    return timer_now() >= t_rd64(CLINT_MTIMECMP0);
}

#endif /* DRIVERS_TIMER_ARM_H */
