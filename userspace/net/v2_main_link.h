/*
 * v2_main_link.h - virtio-net DMA, RX/TX frame plumbing and queue drain.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types, constants
 * and helpers defined above the include site in v2_main.c.
 */
#ifndef V2_MAIN_LINK_H
#define V2_MAIN_LINK_H

/* Publish one chain on (transport, queue) through the kernel DMA window. The
 * ring frame's vpn and the queue index go in a3 (the transport's l1 index is 0:
 * net has one live transport, so the kernel infers it). The kernel validates
 * every descriptor against our own mappings, writes the chain + the available
 * entry into our ring frame, programs the queue registers and kicks; this
 * driver issues no queue-register store at all. Returns 1 on success. */
static int net_submit(struct net_wire *w, unsigned qidx, const struct net_dma_desc *d, unsigned long n)
{
    unsigned long ring_vpn;
    long rc;
    if (!w || !d || n == 0u || n > (unsigned long)NET_QNUM_MAX || qidx > NET_TX_QIDX)
        return 0;
    ring_vpn = (qidx == NET_TX_QIDX) ? w->tx_vpn : w->rx_vpn;
    net_fence();
    rc = u_invoke(V2_INV_DMA_SUBMIT, (long)(uintptr_t)d, (long)n,
                  (long)(ring_vpn | ((unsigned long)qidx << V2_DMA_A3_QIDX_SHIFT)));
    net_fence();
    return rc == 0;
}

/* Post exactly one RX chain on queue 0: 12B virtio-net header @2048 then the
 * 1514B packet buffer @2060, both device-writable (dir FROM_DEV). The device
 * consumes it on the kernel's kick; the chain is re-posted after every
 * completion, because the window keeps one chain in flight. Returns 1 on
 * success. */
static int net_rx_post(struct net_wire *w)
{
    /* 8-byte aligned: the V2_INV_DMA_SUBMIT ABI and the kernel's user-pointer
     * check both require word alignment, and this struct's 4-byte members
     * would otherwise let the compiler place the array at a 4-byte offset. */
    struct net_dma_desc d[2] __attribute__((aligned(8)));
    if (!w || !w->rxf || !w->rxu || w->rx_qnum < 2u)
        return 0;
    d[0].vpn = (uint32_t)w->rx_vpn;
    d[0].off = NET_RX_HDR_OFF;
    d[0].len = NET_VIRTIO_HDR;
    d[0].dir = NET_DMA_DIR_FROM_DEV;
    d[1].vpn = (uint32_t)w->rx_vpn;
    d[1].off = NET_RX_PAY_OFF;
    d[1].len = (uint32_t)NET_PKT_MAX;
    d[1].dir = NET_DMA_DIR_FROM_DEV;
    return net_submit(w, NET_RX_QIDX, d, 2u);
}

/* Fail-closed helper: the link never came up. */
static void net_no_link(void)
{
    u_puts("NET: no link\n");
    u_park();
}

/* Confirm the discovered net transport. The kernel maps EXACTLY the
 * virtio-net transport page it found at boot at NET_UVA (R1.2), so this is
 * a one-page identity check (magic + version 2 + net device id), not a
 * scan; iteration 2 would read an unmapped page. Returns the page or 0. */
static volatile uint32_t *net_find(void)
{
    volatile uint32_t *r = (volatile uint32_t *)NET_UVA;
    if (net_r(r, NET_R_MAGIC) != NET_MAGIC_VAL)
        return 0;
    if (net_r(r, NET_R_VERSION) != 2u)
        return 0;
    if (net_r(r, NET_R_DEVICE_ID) != NET_DEV_NET)
        return 0;
    return r;
}

/* TX completion wait: used.idx reaches `want` (snapshotted BEFORE the
 * chain was published, so a completion that lands during the submit
 * ecall is still accepted) AND the used entry names the head descriptor
 * the kernel planned at slot 0. An idx bump carrying any other id is
 * not our completion: keep waiting (fail closed on timeout). */
static int net_tx_wait_done(struct net_wire *w, uint16_t used_before, uint16_t want)
{
    uint64_t t0 = u_rdtime();
    int p;
    for (p = 0; p < NET_POLL_BOUND; p++)
    { /* bound: NET_POLL_BOUND */
        if (w->txu->idx == want)
        {
            int slot = net_used_slot(used_before, w->tx_qnum);
            net_fence(); /* acquire: used entry lands before the idx bump */
            if (slot >= 0 && net_used_done_ok(used_before, w->tx_qnum, w->txu->ring[slot].id))
                return 1;
        }
        u_yield();
        if (u_rdtime() - t0 > NET_IRQ_TIMEOUT_TICKS)
            return 0;
    }
    return 0;
}

/* A timed-out TX chain stays device-owned: the descriptor in the ring
 * still points at txf until the used idx catches up. Remember it so the
 * next transmit first waits the late completion out instead of copying
 * new bytes over a buffer the device may still read (and instead of
 * submitting over a busy queue). Zero at process start (fresh respawn). */
static uint16_t net_tx_out_before;
static uint16_t net_tx_out_want;
static int net_tx_out_live;

/* Synchronous wire transmit of one frame via the TX queue (queue 1). The
 * caller builds the frame bytes; frames shorter than 60B (ARP's 42B) are
 * zero-padded to the Ethernet minimum, mirroring the phase-2 gratuitous ARP.
 * The chain is published through the kernel DMA window (net_submit writes the
 * descriptor chain + avail entry and kicks queue 1; this driver writes no queue
 * register). Returns 0 on used-ring completion, -1 on timeout (silent: a dead
 * device gets no marker, same as wire-noise discipline) or when a previous
 * timed-out chain is still outstanding. The device ISR is acked on success;
 * the kernel IRQ notify bit is left accumulated (no V2_WAIT here: it blocks,
 * and nothing waits on it again). Single outstanding chain only, enforced by
 * the window and by callers serializing (one server thread), so descriptor
 * reuse is race-free. Same rdtime-deadline + V2_YIELD bounded poll idiom. */
static int net_tx_frame(struct net_wire *w, const uint8_t *frame, unsigned long len)
{
    struct net_dma_desc d[2] __attribute__((aligned(8)));
    unsigned long wlen;
    unsigned long i;
    uint16_t before;
    uint16_t want;
    uint32_t isr;
    if (!w || !w->regs || !w->txf || !w->txu || !frame)
        return -1;
    if (!net_tx_len_ok(len) || w->tx_qnum < 2u)
        return -1;
    /* Previous chain timed out: it still owns txf. Wait for its late
     * completion before touching the buffer; refuse (copy nothing,
     * submit nothing) while it has not landed. */
    if (net_tx_out_live)
    {
        if (!net_tx_wait_done(w, net_tx_out_before, net_tx_out_want))
            return -1;
        net_tx_out_live = 0;
    }
    wlen = len < (unsigned long)NET_ETH_MIN ? (unsigned long)NET_ETH_MIN : len;
    for (i = 0; i < len; i++) /* bound: 1514 */
        w->txf[NET_TX_PAY_OFF + i] = frame[i];
    for (; i < wlen; i++) /* bound: 60 -- pad to Ethernet minimum */
        w->txf[NET_TX_PAY_OFF + i] = 0;
    /* 2-desc device-READ chain: 12B virtio-net header @2048 (zeros, laid down
     * once at init) + the frame @2060. The kernel writes the chain into our TX
     * ring frame and kicks queue 1; this driver issues no QNOTIFY (a driver-side
     * store would fault and be served as a kick of queue 0, the wrong queue). */
    d[0].vpn = (uint32_t)w->tx_vpn;
    d[0].off = NET_TX_HDR_OFF;
    d[0].len = NET_VIRTIO_HDR;
    d[0].dir = NET_DMA_DIR_TO_DEV;
    d[1].vpn = (uint32_t)w->tx_vpn;
    d[1].off = NET_TX_PAY_OFF;
    d[1].len = (uint32_t)wlen;
    d[1].dir = NET_DMA_DIR_TO_DEV;
    /* Snapshot the expected completion BEFORE publishing: the device
     * may complete during the submit ecall, and reading used.idx only
     * afterwards would expect one completion too many. */
    before = w->txu->idx;
    want = net_tx_want_idx(before);
    if (!net_submit(w, NET_TX_QIDX, d, 2u))
        return -1;
    net_tx_out_before = before;
    net_tx_out_want = want;
    net_tx_out_live = 1;
    if (!net_tx_wait_done(w, before, want))
        return -1; /* still device-owned: see net_tx_out_live above */
    net_tx_out_live = 0;
    isr = net_r(w->regs, NET_R_ISTATUS);
    if (isr)
        net_w(w->regs, NET_R_IACK, isr);
    net_fence();
    return 0;
}

/* Bounded drain of the shared datagram queue (boot-query cleanup: stale
 * or foreign datagrams must not pollute the service loop). Same
 * depth+terminal-EMPTY bound as the S_CLOSE drain. */
static void net_queue_drain(uint8_t *tmp, unsigned long tcap)
{
    int k;
    for (k = 0; k <= (int)NET_UDP_QDEPTH; k++) /* bound: 4+1 */
    {
        if (net_udp_recv(tmp, tcap, 0, 0, 0) == -(NET_ERR_EMPTY))
            break;
    }
}

#endif /* V2_MAIN_LINK_H */
