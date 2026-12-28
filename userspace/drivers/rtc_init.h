/*
 * rtc_init.h - capability validation and device initialization.
 *
 * Verbatim split from rtc.c; included only by rtc.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * alarm state and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_RTC_INIT_H
#define DRIVERS_RTC_INIT_H

bool rtc_driver_init(rtc_caps_t c) {
    r_regs = NULL;
    memset(&r_caps, 0, sizeof(r_caps));
    if (c.mmio_base == 0 || c.mmio_len < RTC_MIN_LEN) return false;
#ifdef __CHERI_PURE_CAPABILITY__
    __capability void *cap = (void *)c.mmio_base;
    if (!__builtin_cheri_tag_get(cap)) return false;
    if (__builtin_cheri_length_get(cap) < c.mmio_len) return false;
    r_regs = (__capability volatile uint32_t *)cap;
#else
    if (c.mmio_base != RTC_BASE_EXPECT) return false;
#if defined(__riscv)
    r_regs = (volatile uint32_t *)c.mmio_base;
#else
    /* Host model: the device-owned wall clock persists across init and
     * reboot (real HW time never resets); only the alarm state is fresh. */
    memset(host_rtc, 0, sizeof(host_rtc));
    r_regs = (volatile uint32_t *)host_rtc;
    host_rtc[RTC_TIME_LOW / 4u] = (uint32_t)(host_ns & 0xffffffffu);
    host_rtc[RTC_TIME_HIGH / 4u] = (uint32_t)(host_ns >> 32);
#endif
#endif
    r_caps = c;
    memset(&r_st, 0, sizeof(r_st));
    r_alarm_armed = false;
    r_alarm_ns = 0;
    r_wr(RTC_IRQ_EN, 0u);
    r_wr(RTC_CLEAR_ALARM, 1u);
#if !defined(__riscv)
    host_rtc[RTC_ALARM_STAT / 4u] = 0u;
#endif
    return true;
}

#endif /* DRIVERS_RTC_INIT_H */
