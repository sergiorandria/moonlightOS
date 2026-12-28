/*
 * v2_main_rx_udp.h - validated UDP RX handling, waiter match and live loopback echo.
 *
 * Verbatim loop-body fragment from v2_main.c; included inside net_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef NET_V2_MAIN_RX_UDP_H
#define NET_V2_MAIN_RX_UDP_H

                    /* Live-wire proof: first validated UDP only. */
                    if (!rx_ok_done)
                    {
                        u_puts("NET: rx ok\n");
                        rx_ok_done = 1;
                    }
                    /* Phase-1 live loopback: echo the datagram to its
                     * sender with ports swapped, exercising the UDP send
                     * path on live traffic. Reflected only when addressed
                     * to us (never broadcast/foreign floods). Per-socket
                     * carve: unbound-port datagrams are purged by the same
                     * demux gate above (never park, never echo); the echo
                     * below reads only this frame's bound socket slot via
                     * recv_from. A waiter armed on that port wins the new
                     * arrival (S_DATA via ASEND, waiter cleared); the echo
                     * takes only the leftover. rxcopy is free for reuse as
                     * the dequeue buffer (classification is done). */
                    {
                        uint32_t sip = 0;
                        uint16_t sport = 0;
                        uint16_t local = 0;
                        unsigned ihl;
                        uint32_t dip;
                        int trunc = 0;
                        int ngot;
                        int consumed = 0; /* waiter took this arrival: skip echo */
                        unsigned long flen = 0;
                        int rc;
                        ihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                        dip = (uint32_t)(((uint32_t)rxcopy[30] << 24) | ((uint32_t)rxcopy[31] << 16) |
                                         ((uint32_t)rxcopy[32] << 8) | (uint32_t)rxcopy[33]);
                        /* N1 gate: purge unbound-port datagrams dropped by
                         * the demux (no socket bound there). Port/addr
                         * views are captured before any dequeue overwrites
                         * rxcopy with the payload. */
                        net_udp_drop_if(net_port_unbound);
                        if (ihl >= 20u)
                            local = (uint16_t)(((unsigned)rxcopy[14 + ihl + 2] << 8) | (unsigned)rxcopy[14 + ihl + 3]);
                        /* Waiter match for the new arrival (design Sec 2):
                         * an armed waiter on this frame's port consumes
                         * exactly one queued datagram and is cleared, so a
                         * late duplicate can never double-reply. Stale
                         * waiter (socket closed or re-owned since the arm)
                         * is cleared with the datagram dropped, never
                         * SENDing. Reply path is ASEND: even a vanished
                         * owner cannot wedge the loop. */
                        if (ihl >= 20u)
                        {
                            unsigned wowner = 0;
                            int wsid = net_waiter_match_kind(local, (unsigned)NET_SOCK_UDP, &wowner);
                            if (wsid >= 0)
                            {
                                if (!net_owner_live((long)wsid, wowner))
                                {
                                    net_waiter_clear(wsid);
                                }
                                else
                                {
                                    int wtrunc = 0;
                                    long wgot;
                                    wgot = net_udp_recv_from(local, rxcopy, sizeof(rxcopy), 0, 0, &wtrunc);
                                    if (wgot == -(NET_ERR_EMPTY))
                                    {
                                        /* Lost race (queue full dropped the
                                         * arrival, or a poller took it):
                                         * waiter stays armed for the next
                                         * arrival; echo still skipped this
                                         * pass so nothing is misdelivered. */
                                        consumed = 1;
                                    }
                                    else if (wgot >= 0 && !wtrunc)
                                    {
                                        net_waiter_clear(wsid);
                                        consumed = 1;
                                        if (net_sdata_send((unsigned long)wowner, reply_slot, rxcopy,
                                                           (unsigned long)wgot, 1) != 0)
                                        {
                                            /* MAP failure (~impossible) or
                                             * RSVP occupied: datagram
                                             * already dequeued, dropped
                                             * fail-closed; tell the waiter
                                             * without blocking. */
                                            net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                        }
                                    }
                                    else
                                    {
                                        /* TRUNC unreachable (1514 cap >
                                         * 1472 max); waiter already
                                         * cleared, datagram dropped,
                                         * echo skipped. */
                                        net_waiter_clear(wsid);
                                        consumed = 1;
                                    }
                                }
                            }
                        }
                        if (!consumed)
                            ngot = net_udp_recv_from(local, rxcopy, sizeof(rxcopy), &sip, &sport, &trunc);
                        else
                        {
                            ngot = -(NET_ERR_EMPTY);
                            trunc = 0;
                        }
                        if (ihl >= 20u && dip == NET_IP_SELF && ngot >= 0 && !trunc)
                        {
                            rc = net_stack_udp_send(sip, sport, local, rxcopy, (unsigned long)ngot,
                                                    wire.txf + NET_TX_PAY_OFF, &flen);
                            if (rc == 0)
                            {
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                            }
                            else if (rc == -1 && !park_valid)
                            {
                                /* ARP miss with a free park slot: emit
                                 * ONE request, park ONE datagram. While
                                 * parked, further misses drop newest
                                 * (same discipline as the RX queue). */
                                unsigned long k;
                                for (k = 0; k < (unsigned long)ngot; k++) /* bound: 1472 */
                                    park_pay[k] = rxcopy[k];
                                park_ip = sip;
                                park_dport = sport;
                                park_sport = local;
                                park_len = (unsigned long)ngot;
                                park_t0 = now;
                                park_valid = 1;
                                if (net_arp_build_request(sip, wire.txf + NET_TX_PAY_OFF) != (int)NET_ARP_FRAME_LEN)
                                    park_valid = 0; /* build failed: drop at once */
                                else
                                    (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF,
                                                       (unsigned long)NET_ARP_FRAME_LEN);
                            }
                            /* rc == -2 is impossible (ngot <= 1472);
                             * occupied park: drop newest, silent. */
                        }
                    }

#endif /* NET_V2_MAIN_RX_UDP_H */
