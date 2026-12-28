/*
 * rtc_reboot.h - armed query, stats snapshot and micro-reboot deadline restore.
 *
 * Verbatim split from rtc.c; included only by rtc.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * alarm state and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_RTC_REBOOT_H
#define DRIVERS_RTC_REBOOT_H

bool rtc_alarm_armed(void) { return r_alarm_armed; }

void rtc_driver_stats(rtc_stats_t *out) {
    if (!out) return;
    *out = r_st;
}

void rtc_driver_reboot(void) {
    /* Micro-reboot: device clock keeps running; re-arm the preserved
     * deadline, clamped to now so a deadline that passed while down
     * rings immediately instead of hanging. */
    bool was_armed = r_alarm_armed;
    uint64_t saved = r_alarm_ns;
    uint64_t reads = r_st.reads;
    uint64_t fired = r_st.alarms_fired;
    rtc_caps_t c = r_caps;
    rtc_driver_init(c);
    r_st.reads = reads;
    r_st.alarms_fired = fired;
    if (was_armed) {
        uint64_t now = rtc_now_ns();
        bool overdue = saved <= now;
        uint64_t at = overdue ? now : saved;
        r_wr(RTC_ALARM_HIGH, (uint32_t)(at >> 32));
        r_wr(RTC_ALARM_LOW, (uint32_t)(at & 0xffffffffu));
        r_wr(RTC_IRQ_EN, 1u);
        r_alarm_armed = true;
        r_alarm_ns = at;
        r_st.alarms_set++;
        r_st.last_alarm_ns = at;
#if !defined(__riscv)
        /* Overdue deadline: the device would already be asserting. */
        host_rtc[RTC_ALARM_STAT / 4u] = overdue ? 0u : 1u;
#endif
    }
}

#endif /* DRIVERS_RTC_REBOOT_H */
