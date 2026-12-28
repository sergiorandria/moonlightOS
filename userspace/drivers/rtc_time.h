/*
 * rtc_time.h - torn-safe wall-clock reads and host time advancement.
 *
 * Verbatim split from rtc.c; included only by rtc.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * alarm state and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_RTC_TIME_H
#define DRIVERS_RTC_TIME_H

/* Current wall-clock time in nanoseconds (torn-read safe). */
uint64_t rtc_now_ns(void) {
    if (!r_regs) return 0;
    for (int i = 0; i < 3; i++) {
        uint32_t hi1 = r_rd(RTC_TIME_HIGH);
        uint32_t lo = r_rd(RTC_TIME_LOW);
        uint32_t hi2 = r_rd(RTC_TIME_HIGH);
        if (hi1 == hi2) {
            r_st.reads++;
            return ((uint64_t)hi1 << 32) | lo;
        }
        r_st.torn_retries++;
    }
    /* Persistent rollover storm (pathological): return the latest sample. */
    r_st.reads++;
    return ((uint64_t)r_rd(RTC_TIME_HIGH) << 32) | r_rd(RTC_TIME_LOW);
}

uint64_t rtc_now_s(void) {
    return rtc_now_ns() / RTC_NS_PER_S;
}

/* Test hook: advance the software clock (host) / no-op on target. */
void rtc_sim_advance(uint64_t dns) {
#if !defined(__riscv)
    host_ns += dns;
    host_rtc[RTC_TIME_LOW / 4u] = (uint32_t)(host_ns & 0xffffffffu);
    host_rtc[RTC_TIME_HIGH / 4u] = (uint32_t)(host_ns >> 32);
    /* Model alarm firing: device sets status when now >= alarm. */
    if (r_alarm_armed && host_ns >= r_alarm_ns)
        host_rtc[RTC_ALARM_STAT / 4u] = 0u; /* QEMU clears alarm_running on fire */
#else
    (void)dns;
#endif
}

#endif /* DRIVERS_RTC_TIME_H */
