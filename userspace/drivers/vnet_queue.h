/*
 * vnet_queue.h - virtqueue descriptor, counter and shadow-ring state.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_QUEUE_H
#define DRIVERS_VNET_QUEUE_H

/* --- TX/RX virtqueue layer (host-testable core, MMIO notify on target) ---
 * Split virtqueues q0=RX, q1=TX, 64 descriptors each. Descriptors live in
 * driver memory; packet buffers live in the DMA pool and are validated
 * against the IOMMU window on every enqueue AND on IRQ completion.
 * Bounded work: enqueue is O(1), IRQ drain completes at most QSIZE per queue. */
#define NET_QSIZE 64u
#define NET_MTU 1514u
#define NET_MAX_DRAIN NET_QSIZE

typedef struct {
    uintptr_t paddr;
    uint16_t len;
    uint8_t in_use;   /* descriptor owned by device */
    uint8_t done;     /* device completed, awaiting drain */
    uint8_t failed;   /* malformed completion; do not report success */
} net_desc_t;

typedef struct {
    uint64_t tx_ok;
    uint64_t tx_drop;
    uint64_t rx_ok;
    uint64_t rx_drop;
    uint64_t irqs;
    uint16_t tx_pending;
    uint16_t rx_pending;
} net_stats_t;


static net_desc_t net_txd[NET_QSIZE];
static net_desc_t net_rxd[NET_QSIZE];
static uint16_t net_tx_head, net_rx_head; /* next slot to fill (mod QSIZE) */
static uint16_t net_tx_pending, net_rx_pending;
static net_stats_t net_st;

#endif /* DRIVERS_VNET_QUEUE_H */
