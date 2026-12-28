/*
 * timer_state.h - CLINT layout, capability and stats types, host model and accessors.
 *
 * Verbatim split from timer.c; included only by timer.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * slice and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_TIMER_STATE_H
#define DRIVERS_TIMER_STATE_H

#define CLINT_BASE_EXPECT 0x02000000u
#define CLINT_MSIP_OFF    0x0000u
#define CLINT_MTIMECMP0   0x4000u
#define CLINT_MTIME_OFF   0xBFF8u
#define CLINT_MIN_LEN     0xC000u
#define TIMER_SLICE_TICKS 100000u
#define TIMER_MTIME_HZ    10000000u /* QEMU virt timebase */

typedef struct {
    uintptr_t mmio_base;
    size_t mmio_len;
} timer_caps_t;

typedef struct {
    uint64_t ticks;      /* timer interrupts since init (monotonic) */
    uint64_t rearms;     /* compare re-programs */
    uint64_t overruns;   /* polls that found MTIP already pending */
    uint64_t slices;     /* slices armed */
    uint64_t last_now;   /* last mtime observed */
} timer_stats_t;

static timer_caps_t t_caps;
static volatile uint8_t *t_regs;
#if !defined(__riscv)
static uint8_t host_clint[CLINT_MIN_LEN] __attribute__((aligned(4096)));
static uint64_t host_mtime;
#endif
static timer_stats_t t_st;
static uint64_t t_slice = TIMER_SLICE_TICKS;

static inline uint64_t t_rd64(uint32_t off) {
#if defined(__riscv)
    return *(volatile uint64_t *)(t_regs + off);
#else
    uint64_t v;
    memcpy(&v, (const void *)(t_regs + off), sizeof(v));
    (void)off;
    return v;
#endif
}

static inline void t_wr64(uint32_t off, uint64_t v) {
#if defined(__riscv)
    *(volatile uint64_t *)(t_regs + off) = v;
#else
    memcpy((void *)(t_regs + off), &v, sizeof(v));
#endif
}

#endif /* DRIVERS_TIMER_STATE_H */
