/*
 * v2_main_phase2.h - phase-2 transport bring-up and link proof.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types, constants
 * and helpers defined above the include site in v2_main.c.
 */
#ifndef V2_MAIN_PHASE2_H
#define V2_MAIN_PHASE2_H

/* Phase-2 bring-up: probe, negotiate, DMA, link, RX post, one gratuitous
 * ARP. Fills the caller's wire context on success; returns only on
 * success (any failure parks inside net_no_link or the IRQ-timeout
 * branch). Prints "NET: link up" then "NET: tx ok". The TX completion
 * poll, device ISR ack, and V2_WAIT consumption below are the unchanged
 * phase-2 pattern (Task 4 checklist). */
static void net_phase2(struct net_wire *w)
{
    volatile uint32_t *regs = net_find();
    long slot_tx, slot_rx;
    uint8_t *txf, *rxf;
    uint8_t *arp;
    uint32_t qmax;
    unsigned i;
    uint16_t lsts;
    uint32_t isr;
    long bits;

    /* 1. Probe: no modern net transport behind the U-leaf. */
    if (!regs)
        net_no_link();

    /* 2. Queue geometry, mirrored from the kernel. The kernel programs qnum =
     * min(V2_DMA_DESC_MAX, QUEUE_NUM_MAX) from its own read; we compute the SAME
     * qnum so our used-ring index matches. Both virtio-net queues cap at the
     * same QUEUE_NUM_MAX and the read-only leaf cannot select queue 1, so queue
     * 0's cap (QUEUE_SEL is the reset default 0 here: the kernel negotiates on
     * our first submit) serves both queues. */
    qmax = net_r(regs, NET_R_QMAX);
    if (qmax == 0u)
        net_no_link();
    w->tx_qnum = (uint16_t)(qmax < (uint32_t)NET_QNUM_MAX ? qmax : (uint32_t)NET_QNUM_MAX);
    w->rx_qnum = w->tx_qnum;

    /* 3. Two DMA frames (RW only): TX ring+buffers, RX ring. Their vpns are the
     * a3 ring-frame selectors the kernel resolves against our own mappings; the
     * kernel writes the rings' descriptor + avail halves, the device the used
     * halves at NET_USED_OFF. */
    slot_tx = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    slot_rx = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    if (slot_tx < 0 || slot_rx < 0 || u_invoke(V2_INV_MAP, slot_tx, NET_TX_VPN, 0) != 0 ||
        u_invoke(V2_INV_MAP, slot_rx, NET_RX_VPN, 0) != 0)
        net_no_link();
    txf = (uint8_t *)NET_TX_VA;
    rxf = (uint8_t *)NET_RX_VA;
    w->txf = txf;
    w->rxf = rxf;
    w->tx_vpn = (unsigned long)NET_TX_VPN;
    w->rx_vpn = (unsigned long)NET_RX_VPN;
    w->txu = (volatile struct net_used *)(txf + NET_USED_OFF);
    w->rxu = (volatile struct net_used *)(rxf + NET_USED_OFF);

    /* 4. Zero both pages: the used rings MUST start at 0 (the window's
     * one-outstanding check reads used.idx), and the TX virtio-net header
     * @2048 must be 12 zero bytes. */
    for (i = 0; i < 4096; i++)
    { /* bound: 4096 */
        txf[i] = 0;
        rxf[i] = 0;
    }

    /* 5. Link status (config @0x100: MAC[6] + u16 status, bit0 = LINK_UP). */
    lsts = *(volatile uint16_t *)((uintptr_t)regs + NET_R_CONFIG + 6u);
    if (!(lsts & 1u))
        net_no_link();
    u_puts("NET: link up\n");

    /* 6. Post one RX chain on queue 0 (12B header @2048 + 1514B buffer @2060,
     * both device-writable). The kernel performs the one-time transport
     * negotiation and this queue's setup on the first submit, then kicks. */
    if (!net_rx_post(w))
        net_no_link();

    /* 7. One 60B gratuitous ARP: broadcast dst, QEMU OUI src,
     * ethertype ARP, request, spa == tpa == 10.0.2.15, 18B pad. */
    arp = txf + NET_TX_PAY_OFF;
    arp[0] = 0xff;
    arp[1] = 0xff;
    arp[2] = 0xff;
    arp[3] = 0xff;
    arp[4] = 0xff;
    arp[5] = 0xff;
    arp[6] = 0x52;
    arp[7] = 0x54;
    arp[8] = 0x00;
    arp[9] = 0x12;
    arp[10] = 0x34;
    arp[11] = 0x56;
    arp[12] = 0x08;
    arp[13] = 0x06;
    arp[14] = 0x00;
    arp[15] = 0x01;
    arp[16] = 0x08;
    arp[17] = 0x00;
    arp[18] = 0x06;
    arp[19] = 0x04;
    arp[20] = 0x00;
    arp[21] = 0x01;
    arp[22] = 0x52;
    arp[23] = 0x54;
    arp[24] = 0x00;
    arp[25] = 0x12;
    arp[26] = 0x34;
    arp[27] = 0x56;
    arp[28] = 0x0a;
    arp[29] = 0x00;
    arp[30] = 0x02;
    arp[31] = 0x0f;
    arp[32] = 0x00;
    arp[33] = 0x00;
    arp[34] = 0x00;
    arp[35] = 0x00;
    arp[36] = 0x00;
    arp[37] = 0x00;
    arp[38] = 0x0a;
    arp[39] = 0x00;
    arp[40] = 0x02;
    arp[41] = 0x0f;
    for (i = 42; i < 60; i++) /* bound: 18 */
        arp[i] = 0;

    /* 8. Publish the ARP through the window and wait for its completion. The
     * device context must be live first (net_tx_frame reads w->regs/txf/txu).
     * net_tx_frame submits the 2-desc chain on queue 1 and polls the TX used
     * ring with an rdtime deadline + V2_YIELD between polls (never a spin); a
     * timeout parks fail-closed. */
    w->regs = regs;
    if (net_tx_frame(w, arp, (unsigned long)NET_ETH_MIN) != 0)
    {
        u_puts("NET: irq timeout\n");
        u_park();
    }

    /* 9. Ack the device ISR, then consume the kernel IRQ notify bit
     * (pending: the kernel claimed at the PLIC before waking us). */
    isr = net_r(regs, NET_R_ISTATUS);
    if (isr)
        net_w(regs, NET_R_IACK, isr);
    net_fence();
    /* Consume the IRQ bit (pending: claimed at the PLIC before we woke).
     * The 1 Hz tick wake can return WAIT first with only NET_TICK_BIT
     * set — keep waiting on the same rdtime budget, park fail-closed
     * past it rather than claiming a completion we never saw. */
    bits = 0;
    {
        uint64_t t0 = u_rdtime();
        while ((bits & NET_IRQ_BIT) == 0)
        {
            if (u_rdtime() - t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
                u_park(); /* completion unconfirmed: park with no marker */
            bits = u_wait();
        }
    }
    u_puts("NET: tx ok\n");
}

#endif /* V2_MAIN_PHASE2_H */
