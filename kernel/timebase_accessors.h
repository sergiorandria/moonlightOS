/*
 * timebase_accessors.h - tick delta, hart count and RAM top accessors.
 *
 * Verbatim split from timebase.c; included only by timebase.c in
 * the kernel single-TU build. Not standalone: shares tick and
 * DTB scan state defined in earlier unity headers.
 */
#ifndef TIMEBASE_ACCESSORS_H
#define TIMEBASE_ACCESSORS_H

uint64_t v2_tick_hz(void) { return tick_hz; }

/* Goldfish RTC wall clock (ns since epoch) for CLOCK_REALTIME, hi-lo-hi
 * sampled so a rollover mid-read retries instead of tearing. Returns 0
 * without touching hardware when the DTB had no RTC node. */
int v2_rtc_read_ns(uint64_t *out)
{
    volatile uint32_t *regs;
    uint32_t hi1 = 0, lo = 0, hi2 = 0;
    int i;
    if (!out || v2_rtc_base_v == 0)
        return 0;
    regs = (volatile uint32_t *)(uintptr_t)v2_rtc_base_v;
    for (i = 0; i < 3; i++) /* bound: 3 samples */
    {
        hi1 = regs[1];
        lo = regs[0];
        hi2 = regs[1];
        if (hi1 == hi2)
            break;
    }
    *out = ((uint64_t)hi2 << 32) | (uint64_t)lo;
    return 1;
}

/* Hart count from the DTB /cpus scan (0 = unknown: single-hart assumed). */
unsigned long v2_hart_count(void) { return scan_harts; }

/* Scheduler tick: 10 ms of rdtime counts, whatever the timebase.
 * (100 ms until the SMP entry/BKL fixes landed; the 10 ms gui fault
 * loop that forced 100 ms did not reproduce after them - soak-verified
 * smp1/smp2 boots, 2026-12-27.) */
uint64_t v2_tick_delta(void)
{
    uint64_t d = tick_hz / 100UL;
    return d != 0 ? d : 1UL;
}

/* Top of RAM from the DTB /memory scan (0 = unknown). */
uint64_t v2_mem_top(void) { return scan_mem_top; }

#endif /* TIMEBASE_ACCESSORS_H */
