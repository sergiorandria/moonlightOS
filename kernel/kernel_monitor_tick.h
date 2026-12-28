/*
 * kernel_monitor_tick.h - reset and tick counter helpers.
 *
 * Verbatim split from kernel_monitor.c; included only by
 * kernel_monitor.c inside the KERNEL_MONITOR_ENABLED gate. Not
 * standalone: shares subsystem and global stats in this TU.
 */
#ifndef KERNEL_MONITOR_TICK_H
#define KERNEL_MONITOR_TICK_H

/* ============================================================================
 * Reset
 * ============================================================================ */
void kernel_monitor_reset(void) {
    kernel_monitor_init();
}

/* ============================================================================
 * Tick Counter
 * ============================================================================ */
/* Weak defaults for host tests linking this TU without timebase.c;
 * the kernel build's strong definitions win at link. */
__attribute__((weak)) uint64_t v2_tick_hz(void) { return 10000000ULL; }
__attribute__((weak)) uint64_t v2_tick_delta(void) { return 100000ULL; }

void kernel_monitor_tick(void) {
    tick_counter++;
    global_stats.uptime_ticks++;
    /* Real conversion: tick = v2_tick_delta() rdtime counts. */
    global_stats.uptime_ms += (v2_tick_delta() * 1000ULL) / v2_tick_hz();
}

#endif /* KERNEL_MONITOR_TICK_H */
