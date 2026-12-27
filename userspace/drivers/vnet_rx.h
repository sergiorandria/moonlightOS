/*
 * vnet_rx.h - receive buffer provide and rollback.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_RX_H
#define DRIVERS_VNET_RX_H

/* Enqueue an RX buffer. Device WRITES the packet -> require STORE window. */
bool net_driver_rx_provide(uintptr_t paddr, uint16_t len) {
    if (!virtio_regs) return false;
    if (g_dma_len == 0) return false;
    if (len == 0 || len > NET_MTU) { net_st.rx_drop++; return false; }
    if (!vmm_range_within(g_dma_base, g_dma_len, paddr, len)) {
        net_st.rx_drop++;
        return false;
    }
    if (net_rx_pending >= NET_QSIZE) { net_st.rx_drop++; return false; }
    uint16_t slot = net_rx_head % NET_QSIZE;
    for (uint16_t i = 0; i < NET_QSIZE; i++) {
        uint16_t s = (uint16_t)((slot + i) % NET_QSIZE);
        if (!net_rxd[s].in_use) {
            net_rxd[s].paddr = paddr;
            net_rxd[s].len = len;
            net_rxd[s].in_use = 1;
            net_rxd[s].done = 0;
            net_rxd[s].failed = 0;
            net_rx_pending++;
            net_rx_head = (uint16_t)((s + 1u) % NET_QSIZE);
            net_st.rx_pending = net_rx_pending;
#ifdef __riscv
            /* Real device: program chain + notify; roll back when the
             * ring (device queue size) is full. */
            if (nrx_free_n == 0) {
                net_rxd[s].in_use = 0;
                if (net_rx_pending > 0) net_rx_pending--;
                net_st.rx_pending = net_rx_pending;
                net_st.rx_drop++;
                return false;
            }
            net_chain_program(1, s, nrx_free[--nrx_free_n], paddr, len);
#else
            __asm__ volatile("" ::: "memory");
#endif
            return true;
        }
    }
    net_st.rx_drop++;
    return false;
}

#endif /* DRIVERS_VNET_RX_H */
