/*
 * vnet_reboot.h - micro-reboot state reset and re-initialisation.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_REBOOT_H
#define DRIVERS_VNET_REBOOT_H

void net_driver_reboot(void) {
    /* Micro-reboot: clear state, re-init with same caps - kernel never restarts.
     * The DMA pool window is invalidated here and re-bound on rebind. */
    g_dma_base = 0;
    g_dma_len = 0;
    memset(net_txd, 0, sizeof(net_txd));
    memset(net_rxd, 0, sizeof(net_rxd));
    net_tx_head = net_rx_head = 0;
    net_tx_pending = net_rx_pending = 0;
    memset(&net_st, 0, sizeof(net_st));
    net_driver_init(caps);
}

#endif /* DRIVERS_VNET_REBOOT_H */
