/*
 * v2_main_rx.h - wire RX completion drain and per-class packet dispatch.
 *
 * Verbatim loop-body fragment from v2_main.c; included inside net_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef NET_V2_MAIN_RX_H
#define NET_V2_MAIN_RX_H

        /* Wire RX: level-check the RX used ring every iteration (not only
         * when an IRQ bit is set: a completion that landed before this
         * loop's first V2_WAIT must still be observed). Completions are
         * counted, not edge-compared: completion i lands at ring[i % qnum]
         * with used len = 12 (virtio header) + pktlen, packet bytes at
         * rxf+2060. Each completion re-posts the single RX chain (the window
         * keeps one chain in flight). Drain is bounded per iteration so a
         * burst completion (repost -> instant device completion) cannot
         * starve RPC/retry/tick, which run once per outer iteration; the
         * level check re-enters next pass without waiting for a new IRQ. */
        unsigned rx_drain;
        for (rx_drain = 0; rx_drain < 16u && wire.rxu->idx != rx_seen; rx_drain++) /* bound: 16 */
        {
            unsigned long wlen = (unsigned long)wire.rxu->ring[rx_seen % wire.rx_qnum].len;
            uint32_t isr;
            net_fence(); /* acquire: DMA bytes land before the idx bump */
            rx_seen++;   /* consume one completion (wrap-safe uint16_t count) */
            /* Ack the device latch on every RX observation, even drops:
             * pure-RX iterations (foreign/broadcast, non-UDP, invalid
             * wlen) must not leave ISTATUS asserted or the device may
             * suppress further interrupts. */
            isr = net_r(wire.regs, NET_R_ISTATUS);
            if (isr)
                net_w(wire.regs, NET_R_IACK, isr);
            net_fence();
            if (wlen >= (unsigned long)NET_VIRTIO_HDR + 14u &&
                wlen <= (unsigned long)NET_VIRTIO_HDR + (unsigned long)NET_PKT_MAX)
            {
                unsigned long pktlen = wlen - (unsigned long)NET_VIRTIO_HDR;
                unsigned long i;
                int cls;
                for (i = 0; i < pktlen; i++) /* bound: 1514 */
                    rxcopy[i] = wire.rxf[NET_RX_PAY_OFF + i];
                cls = net_stack_rx(rxcopy, pktlen);
                if (cls == NET_CLASS_UDP)
                {
#include "v2_main_rx_udp.h"
                }
                else if (cls == NET_CLASS_ICMP)
                {
                    /* Answer echo requests for our IP (reply built from
                     * the copied request; checksums recomputed). */
                    unsigned long replen = 0;
                    if (net_stack_icmp_reply(rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen) == 0)
                        (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, replen);
                }
                else if (cls == NET_CLASS_TCP)
                {
#include "v2_main_rx_tcp.h"
                }
                else if (cls == NET_CLASS_ARP)
                {
#include "v2_main_rx_arp.h"
                }
                /* All other classes: classify-and-drop preserved (no marker). */
            }
            /* Repost the RX chain for the next frame (one chain in flight). */
            if (!net_rx_post(&wire))
                u_puts("NET: rx post fail\n");
        }

#endif /* NET_V2_MAIN_RX_H */
