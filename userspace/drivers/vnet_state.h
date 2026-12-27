/*
 * vnet_state.h - driver capabilities, transport prototypes and DMA window state.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_STATE_H
#define DRIVERS_VNET_STATE_H

typedef struct { uintptr_t mmio_base; size_t mmio_len; uint32_t irq; } drv_caps_t;
static drv_caps_t caps;
static volatile uint32_t *virtio_regs;

#ifdef __riscv
/* Real target transport (defined below the queue core). */
static bool net_transport_probe(void);
static void net_chain_program(int is_rx, uint16_t s, uint8_t p,
                              uintptr_t paddr, uint16_t len);
static void net_drain_queue(int is_rx);
#endif

/* --- DMA pool window: the only region this driver may name to the device --- */
static uintptr_t g_dma_base = 0;
static size_t g_dma_len = 0;

#endif /* DRIVERS_VNET_STATE_H */
