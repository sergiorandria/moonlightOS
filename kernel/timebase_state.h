/*
 * timebase_state.h - default timebase, tick rate and platform base globals.
 *
 * Verbatim split from timebase.c; included only by timebase.c in
 * the kernel single-TU build. Not standalone: shares tick and
 * DTB scan state defined in earlier unity headers.
 */
#ifndef TIMEBASE_STATE_H
#define TIMEBASE_STATE_H

#define V2_TIMEBASE_DEFAULT_HZ 10000000UL
#define V2_FDT_MAGIC 0xd00dfeedu
#define V2_FDT_MAX_BYTES (16UL * 1024UL * 1024UL)

static uint64_t tick_hz = V2_TIMEBASE_DEFAULT_HZ;

/* DTB-authoritative platform bases (defaults: QEMU virt constants).
 * Set from the DTB scan in v2_timebase_init_from_dtb before any
 * device discovery runs. */
unsigned long v2_plic_base_v = PLIC_BASE;
unsigned long v2_uart_base_v = UART_MMIO_PHYS;
unsigned long v2_virtio_base_v = VIRTIO0_BASE;
unsigned long v2_rtc_base_v; /* 0 = no RTC node in DTB (REALTIME refused) */

#endif /* TIMEBASE_STATE_H */
