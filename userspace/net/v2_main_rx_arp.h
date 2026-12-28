/*
 * v2_main_rx_arp.h - ARP reply and parked-send flush.
 *
 * Verbatim loop-body fragment from v2_main.c; included inside net_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef NET_V2_MAIN_RX_ARP_H
#define NET_V2_MAIN_RX_ARP_H

                    uint32_t rip = 0;
                    uint8_t rmac[6];
                    /* Answer requests for our IP (reply built from the
                     * copied request; 42B padded to 60B on TX). */
                    if (net_arp_need_reply(&rip, rmac) &&
                        net_arp_build_reply(rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF) == (int)NET_ARP_FRAME_LEN)
                        (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, (unsigned long)NET_ARP_FRAME_LEN);
                    /* Parked-send flush: this learn may have resolved it.
                     * The flag clears before TX so the datagram sends
                     * (here) or times out (above) exactly once. A -1 here
                     * is impossible (lookup just hit, no tick between on
                     * one thread); -2 is impossible by length. */
                    if (park_valid)
                    {
                        uint8_t dmac[6];
                        if (net_arp_lookup(park_ip, dmac) == 0)
                        {
                            unsigned long flen2 = 0;
                            park_valid = 0;
                            if (net_stack_udp_send(park_ip, park_dport, park_sport, park_pay, park_len,
                                                   wire.txf + NET_TX_PAY_OFF, &flen2) == 0)
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen2);
                        }
                    }

#endif /* NET_V2_MAIN_RX_ARP_H */
