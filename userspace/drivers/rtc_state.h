/*
 * rtc_state.h - Goldfish registers, capability and stats types, host model and accessors.
 *
 * Verbatim split from rtc.c; included only by rtc.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * alarm state and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_RTC_STATE_H
#define DRIVERS_RTC_STATE_H

#define RTC_BASE_EXPECT 0x101000u
#define RTC_TIME_LOW    0x00u
#define RTC_TIME_HIGH   0x04u
#define RTC_ALARM_LOW   0x08u
#define RTC_ALARM_HIGH  0x0cu
#define RTC_IRQ_EN      0x10u
#define RTC_CLEAR_ALARM 0x14u
#define RTC_ALARM_STAT  0x18u
#define RTC_CLEAR_INT   0x1cu
#define RTC_MIN_LEN     0x20u
#define RTC_VIRT_IRQ    11u
#define RTC_NS_PER_S    1000000000ull

typedef struct {
    uintptr_t mmio_base;
    size_t mmio_len;
    uint32_t irq; /* expect RTC_VIRT_IRQ on riscv-virt */
} rtc_caps_t;

typedef struct {
    uint64_t reads;
    uint64_t alarms_set;
    uint64_t alarms_fired;
    uint64_t irqs;
    uint64_t torn_retries;
    uint64_t last_alarm_ns;
} rtc_stats_t;

static rtc_caps_t r_caps;
static volatile uint32_t *r_regs;
#if !defined(__riscv)
static uint32_t host_rtc[8] __attribute__((aligned(4096)));
static uint64_t host_ns;
#endif
static rtc_stats_t r_st;
static bool r_alarm_armed;
static uint64_t r_alarm_ns;

static inline uint32_t r_rd(uint32_t off) {
    return *(volatile uint32_t *)((uintptr_t)r_regs + off);
}

static inline void r_wr(uint32_t off, uint32_t v) {
    *(volatile uint32_t *)((uintptr_t)r_regs + off) = v;
}

#endif /* DRIVERS_RTC_STATE_H */
