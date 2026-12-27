/*
 * vnet_tx.h - transmit packet enqueue and rollback.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_TX_H
#define DRIVERS_VNET_TX_H

/* Enqueue a TX packet. Device READS the buffer -> require LOAD window. */
bool net_driver_tx(uintptr_t paddr, uint16_t len) {
    if (!virtio_regs) return false;
    if (g_dma_len == 0) return false;
    if (len == 0 || len > NET_MTU) { net_st.tx_drop++; return false; }
    if (!vmm_range_within(g_dma_base, g_dma_len, paddr, len)) {
        net_st.tx_drop++;
        return false;
    }
    if (net_tx_pending >= NET_QSIZE) { net_st.tx_drop++; return false; }
    uint16_t slot = net_tx_head % NET_QSIZE;
    /* Linear-probe for a free slot (bounded: QSIZE steps) */
    for (uint16_t i = 0; i < NET_QSIZE; i++) {
        uint16_t s = (uint16_t)((slot + i) % NET_QSIZE);
        if (!net_txd[s].in_use) {
            net_txd[s].paddr = paddr;
            net_txd[s].len = len;
            net_txd[s].in_use = 1;
            net_txd[s].done = 0;
            net_txd[s].failed = 0;
            net_tx_pending++;
            net_tx_head = (uint16_t)((s + 1u) % NET_QSIZE);
            net_st.tx_pending = net_tx_pending;
#ifdef __riscv
            /* Real device: program chain + notify; roll back when the
             * ring (device queue size) is full. */
            if (ntx_free_n == 0) {
                net_txd[s].in_use = 0;
                if (net_tx_pending > 0) net_tx_pending--;
                net_st.tx_pending = net_tx_pending;
                net_st.tx_drop++;
                return false;
            }
            net_chain_program(0, s, ntx_free[--ntx_free_n], paddr, len);
#else
            __asm__ volatile("" ::: "memory");
#endif
            return true;
        }
    }
    net_st.tx_drop++;
    return false;
}

#endif /* DRIVERS_VNET_TX_H */
