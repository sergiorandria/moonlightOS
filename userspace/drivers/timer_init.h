/*
 * timer_init.h - capability validation and slice reset.
 *
 * Verbatim split from timer.c; included only by timer.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * slice and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_TIMER_INIT_H
#define DRIVERS_TIMER_INIT_H

bool timer_driver_init(timer_caps_t c) {
    t_regs = NULL;
    memset(&t_caps, 0, sizeof(t_caps));
    if (c.mmio_base == 0 || c.mmio_len < CLINT_MIN_LEN) return false;
#ifdef __CHERI_PURE_CAPABILITY__
    __capability void *cap = (void *)c.mmio_base;
    if (!__builtin_cheri_tag_get(cap)) return false;
    if (__builtin_cheri_length_get(cap) < c.mmio_len) return false;
    t_regs = (__capability volatile uint8_t *)cap;
#else
    if (c.mmio_base != CLINT_BASE_EXPECT) return false;
#if defined(__riscv)
    t_regs = (volatile uint8_t *)c.mmio_base;
#else
    memset(host_clint, 0, sizeof(host_clint));
    t_regs = (volatile uint8_t *)host_clint;
    host_mtime = 0;
#endif
#endif
    t_caps = c;
    /* ticks preserved across micro-reboot by design (see reboot below);
     * fresh init starts at zero. */
    t_slice = TIMER_SLICE_TICKS;
    return true;
}

#endif /* DRIVERS_TIMER_INIT_H */
