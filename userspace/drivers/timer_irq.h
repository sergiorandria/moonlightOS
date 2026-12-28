/*
 * timer_irq.h - tick handling, stats snapshot and micro-reboot.
 *
 * Verbatim split from timer.c; included only by timer.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * slice and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_TIMER_IRQ_H
#define DRIVERS_TIMER_IRQ_H

/* Handle one timer tick: if fired, count it and re-arm one slice ahead.
 * Returns 1 when a tick fired, 0 otherwise. MTIP clears when the compare
 * moves ahead of mtime (no separate clear register on CLINT). */
int timer_driver_handle_irq(void) {
    if (!t_regs) return 0;
    if (!timer_pending()) return 0;
    uint64_t now = timer_now();
    uint64_t cmp = t_rd64(CLINT_MTIMECMP0);
    if (now < cmp) {
        t_st.overruns++; /* raced: fired bit set but compare still ahead */
        return 0;
    }
    t_st.ticks++;
    /* Catch up whole slices so a long-blackout tick doesn't burst: the
     * next compare is strictly ahead of now (bounded single re-arm). */
    uint64_t next = t_slice > UINT64_MAX - now ? UINT64_MAX : now + t_slice;
    if (next <= now && now != UINT64_MAX)
        next = UINT64_MAX;
    t_wr64(CLINT_MTIMECMP0, next);
    t_st.rearms++;
    return 1;
}

uint64_t timer_ticks(void) { return t_st.ticks; }

void timer_driver_stats(timer_stats_t *out) {
    if (!out) return;
    *out = t_st;
}

void timer_driver_reboot(void) {
    /* Micro-reboot: compare re-armed from the preserved tick base so time
     * never goes backwards for scheduler consumers. FIFOs: none. */
    uint64_t ticks = t_st.ticks;
    uint64_t slices = t_st.slices;
    timer_caps_t c = t_caps;
    uint64_t slice = t_slice;
    timer_driver_init(c);
    t_st.ticks = ticks;
    t_st.slices = slices;
    timer_arm(slice);
}

#endif /* DRIVERS_TIMER_IRQ_H */
