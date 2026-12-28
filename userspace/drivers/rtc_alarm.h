/*
 * rtc_alarm.h - one-shot alarm arming, pending test and IRQ handling.
 *
 * Verbatim split from rtc.c; included only by rtc.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * alarm state and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_RTC_ALARM_H
#define DRIVERS_RTC_ALARM_H

/* Arm a one-shot alarm ns nanoseconds from now (0 disarms). */
bool rtc_set_alarm_ns(uint64_t dns) {
    if (!r_regs) return false;
    if (dns == 0) {
        r_wr(RTC_CLEAR_ALARM, 1u);
        r_wr(RTC_IRQ_EN, 0u);
        r_alarm_armed = false;
        return true;
    }
    uint64_t now = rtc_now_ns();
    if (dns > UINT64_MAX - now) return false;
    uint64_t at = now + dns;
    /* Goldfish RTC re-evaluates the alarm when ALARM_LOW is written, so
     * program the high half first and make the low-half write commit it. */
    r_wr(RTC_ALARM_HIGH, (uint32_t)(at >> 32));
    r_wr(RTC_ALARM_LOW, (uint32_t)(at & 0xffffffffu));
    r_wr(RTC_IRQ_EN, 1u);
    r_alarm_armed = true;
    r_alarm_ns = at;
#if !defined(__riscv)
    host_rtc[RTC_ALARM_STAT / 4u] = 1u; /* alarm_running */
#endif
    r_st.alarms_set++;
    r_st.last_alarm_ns = at;
    return true;
}

bool rtc_alarm_pending(void) {
    if (!r_regs) return false;
    /* QEMU's ALARM_STATUS exposes alarm_running, not irq_pending. Once an
     * armed alarm stops running, Goldfish has fired its interrupt. */
    return r_alarm_armed && r_rd(RTC_ALARM_STAT) == 0u;
}

/* Handle the alarm IRQ: clear device state, count, disarm (one-shot). */
int rtc_driver_handle_irq(void) {
    if (!r_regs) return 0;
    r_st.irqs++;
    if (!rtc_alarm_pending()) return 0;
    r_wr(RTC_CLEAR_INT, 1u);
    r_wr(RTC_CLEAR_ALARM, 1u);
    r_wr(RTC_IRQ_EN, 0u);
#if !defined(__riscv)
    host_rtc[RTC_ALARM_STAT / 4u] = 0u;
#endif
    r_alarm_armed = false;
    r_st.alarms_fired++;
    return 1;
}

#endif /* DRIVERS_RTC_ALARM_H */
