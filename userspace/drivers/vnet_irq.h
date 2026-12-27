/*
 * vnet_irq.h - interrupt completion drain and accounting.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_IRQ_H
#define DRIVERS_VNET_IRQ_H

void net_driver_handle_irq(void) {
    if (!virtio_regs) return;
    uint32_t status = virtio_regs[4];
    net_st.irqs++;
#ifdef __riscv
    /* Real completion path: used rings -> shadow done flags. */
    (void)vmm_irq_ack(virtio_regs);
    net_drain_queue(1); /* TX first: frees transmit buffers promptly */
    net_drain_queue(0);
#endif
    /* Per-slot re-validation: a buffer that has left the pool window turns
     * completions into drops here. No DMA memory is touched on this path
     * (accounting only), so a shrunken window is safe without an early-out —
     * and pending slots can never leak. */
    /* Drain TX completions (bounded): re-check each buffer, then free it. */
    uint32_t drained = 0;
    for (uint16_t i = 0; i < NET_QSIZE && drained < NET_MAX_DRAIN; i++) {
        if (!net_txd[i].in_use || !net_txd[i].done) continue;
        bool ok = false;
        if (vmm_range_within(g_dma_base, g_dma_len, net_txd[i].paddr, net_txd[i].len))
            ok = true;
        net_txd[i].in_use = 0;
        net_txd[i].done = 0;
        if (net_tx_pending > 0) net_tx_pending--;
                if (ok && !net_txd[i].failed) net_st.tx_ok++;
        else net_st.tx_drop++;
                net_txd[i].failed = 0;
        drained++;
    }
    /* Drain RX completions (bounded): device-filled buffers need STORE. */
    drained = 0;
    for (uint16_t i = 0; i < NET_QSIZE && drained < NET_MAX_DRAIN; i++) {
        if (!net_rxd[i].in_use || !net_rxd[i].done) continue;
        bool ok = false;
        if (!net_rxd[i].failed &&
            vmm_range_within(g_dma_base, g_dma_len, net_rxd[i].paddr, net_rxd[i].len))
            ok = true;
        net_rxd[i].in_use = 0;
        net_rxd[i].done = 0;
        if (net_rx_pending > 0) net_rx_pending--;
        if (ok) net_st.rx_ok++;
        else net_st.rx_drop++;
        net_rxd[i].failed = 0;
        drained++;
    }
    net_st.tx_pending = net_tx_pending;
    net_st.rx_pending = net_rx_pending;
    (void)status;
    /* Acknowledge IRQ via Notification (async, no syscall shared memory) */
    /* In production: moonlight_call(irq_ntfn, &badge) would clear pending */
    /* Ensure we never touch kernel memory: virtio_regs is bounded CHERI cap, OOB traps */
    __asm__ volatile("" ::: "memory");
}

#endif /* DRIVERS_VNET_IRQ_H */
