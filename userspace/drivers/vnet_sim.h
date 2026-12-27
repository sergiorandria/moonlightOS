/*
 * vnet_sim.h - simulation completion hooks and statistics snapshot.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_SIM_H
#define DRIVERS_VNET_SIM_H

/* Test/target hook: mark up to n owned descriptors complete (device wrote
 * used ring + raised IRQ). Returns number marked. */
uint16_t net_driver_sim_complete_tx(uint16_t n) {
    uint16_t marked = 0;
    for (uint16_t i = 0; i < NET_QSIZE && marked < n; i++) {
        if (net_txd[i].in_use && !net_txd[i].done) {
            net_txd[i].done = 1;
            marked++;
        }
    }
    return marked;
}

uint16_t net_driver_sim_recv(uint16_t n, uint16_t paylen) {
    uint16_t marked = 0;
    for (uint16_t i = 0; i < NET_QSIZE && marked < n; i++) {
        if (net_rxd[i].in_use && !net_rxd[i].done) {
            if (paylen <= net_rxd[i].len) {
                net_rxd[i].len = paylen ? paylen : net_rxd[i].len;
                net_rxd[i].done = 1;
                marked++;
            }
        }
    }
    return marked;
}

void net_driver_stats(net_stats_t *out) {
    if (!out) return;
    *out = net_st;
    out->tx_pending = net_tx_pending;
    out->rx_pending = net_rx_pending;
}

#endif /* DRIVERS_VNET_SIM_H */
