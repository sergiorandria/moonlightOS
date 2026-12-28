/*
 * dma_window_state.h - per-owner transport and queue records.
 *
 * Verbatim split from dma_window.c; included only by dma_window.c
 * in the kernel single-TU build. Not standalone: shares queue
 * records and device helpers defined in earlier unity headers.
 */
#ifndef DMA_WINDOW_STATE_H
#define DMA_WINDOW_STATE_H

/* Per-(owner, transport, queue) record: the kernel's own view of the one ring
 * it programmed for one queue. Kept kernel-side: the frame only carries what
 * the device must see. An owner with two live transports (gui: kbd + mouse)
 * uses two records named by transport_vpn1 (0 = the owner's single inferred
 * transport); an owner with two queues on one transport (net: RX 0, TX 1) uses
 * two records named by qidx. `negotiated` is per TRANSPORT (a device is reset
 * and negotiated once, and re-running it would wipe its queues), `qready` per
 * QUEUE (each queue's geometry is its own). */
typedef struct
{
    unsigned long ring_vpn;
    uint8_t transport_vpn1; /* 0 = single-transport owner (inferred) */
    uint8_t qidx;           /* which queue of that transport (net: 0 RX, 1 TX) */
    uint8_t bound;          /* this slot holds (transport_vpn1, qidx) */
    uint8_t negotiated;     /* device handshake done for this transport */
    uint8_t qready;         /* this queue's geometry + QUEUE_READY done */
    uint8_t published;      /* at least one chain published (avail_idx live) */
    uint32_t qnum;          /* programmed queue length = min(DESC_MAX, NUM_MAX) */
    uint16_t avail_idx;     /* the avail index the kernel last published */
} v2_dma_q_t;

static v2_dma_q_t dma_q[NTHREADS][V2_DMA_Q_SLOTS];

/* The queue record for (tid, transport_vpn1, qidx): the existing one if this
 * (transport, queue) already has a ring, else the first free slot (NULL when a
 * non-converted owner somehow names a further (transport, queue) - fail
 * closed). */
static v2_dma_q_t *dma_q_for(unsigned long tid, unsigned long transport_vpn1, unsigned long qidx)
{
    v2_dma_q_t *free_slot = 0;
    int i;
    for (i = 0; i < V2_DMA_Q_SLOTS; i++)
    { /* bound: V2_DMA_Q_SLOTS */
        v2_dma_q_t *q = &dma_q[tid][i];
        if (q->bound && (unsigned long)q->transport_vpn1 == transport_vpn1 && (unsigned long)q->qidx == qidx)
            return q;
        if (!q->bound && free_slot == 0)
            free_slot = q;
    }
    return free_slot;
}

/* Has the device behind (tid, transport_vpn1) already been negotiated? The
 * handshake (STATUS reset + features + FEATURES_OK) must run ONCE per
 * transport: a second run would reset the device and wipe the queues set up so
 * far. The second queue of the same transport finds the flag set by the
 * first. */
static int dma_dev_negotiated(unsigned long tid, unsigned long transport_vpn1)
{
    int i;
    for (i = 0; i < V2_DMA_Q_SLOTS; i++)
    { /* bound: V2_DMA_Q_SLOTS */
        v2_dma_q_t *q = &dma_q[tid][i];
        if (q->negotiated && (unsigned long)q->transport_vpn1 == transport_vpn1)
            return 1;
    }
    return 0;
}

#endif /* DMA_WINDOW_STATE_H */
