/*
 * v2_main_rpc_send.h - S_SEND payload phase (T_FWD announcement) handler body.
 *
 * Verbatim loop-body fragment from v2_main.c; included inside net_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef NET_V2_MAIN_RPC_SEND_H
#define NET_V2_MAIN_RPC_SEND_H

                /* S_SEND payload phase: a literal T_FWD announcement
                 * [slot, len, h] from the phase-1 sender ("announced like
                 * T_FWD": same MAP/verify discipline). Firewall T_FWDs can
                 * never land here (first branch + sqb guard); replying is
                 * safe because the phase-1 S_OK promised exactly one
                 * completion reply to this waiter. Anything else shaped
                 * like T_FWD (no pending, other sender) falls through to
                 * the silent drop. */
                unsigned long slot = (unsigned long)buf[1];
                unsigned long len = (unsigned long)buf[2];
                uint64_t h = buf[3];
                int sid = pend_sock;
                uint32_t dip = pend_ip;
                uint16_t dport = pend_port;
                uint16_t sport;
                const uint8_t *pay;
                unsigned long flen = 0;
                int rc;
                pend_valid = 0; /* consume exactly once, before any TX */
                if (!net_sock_owned((long)sid, snd))
                {
                    /* Socket closed or reowned between phases: error,
                     * no cap touched. */
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (len < 1 || len > (unsigned long)NET_UDP_PARK_PAY)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (u_invoke(V2_INV_MAP, (long)slot, (long)NET_SCRATCH_MAP_VPN, 0) != 0)
                {
                    /* No granted cap behind the announcement (same race
                     * the T_FWD INVALID check drops); here the sender
                     * waits, so answer instead of dropping. */
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    pay = (const uint8_t *)NET_SCRATCH_VA;
                    if (qube_fnv1a(pay, len) != h)
                    {
                        net_in_slot_done(slot);
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                    else if (net_socks[sid].kind == (uint8_t)NET_SOCK_TCP)
                    {
                        /* TCP send seam: the peer is fixed at SYN time, so
                         * the routing phase's ip/port are ignored. The
                         * seam gates ESTABLISHED + MSS 536 + stop-and-wait
                         * (a retry-armed TCB rejects the second send) and
                         * parks one in-order segment; anything else answers
                         * S_ERR with no frame. Runs pre-unmap (pay is mapped). */
                        const uint8_t *txp;
                        unsigned long k;
                        rc = net_sock_send(sid, pay, len);
                        net_in_slot_done(slot);
                        if (rc < 0)
                        {
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                        else
                        {
                            /* Arm the retry deadline (slice Sec 2): the seam
                             * just parked a fresh in-order segment with a
                             * cleared budget, so the per-pass poll below
                             * resends it verbatim past the deadline until
                             * a covering ACK disarms (same pass) or the
                             * 5th expiry RST-aborts. Arms even when the TX
                             * below misses: the parked frame is what the
                             * poll resends. */
                            (void)net_sock_tcp_retry_arm(sid, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS);
                            txp = net_sock_tcp_tx_for(sid, &flen);
                            if (!txp || flen == 0 || flen > (unsigned long)NET_PKT_MAX)
                            {
                                net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                            }
                            else
                            {
                                for (k = 0; k < flen; k++) /* bound: 1514 */
                                    (wire.txf + NET_TX_PAY_OFF)[k] = txp[k];
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                                net_rpc_reply(snd, (uint64_t)S_OK, 0);
                            }
                        }
                    }
                    else
                    {
                        sport = net_socks[sid].port;
                        rc = net_stack_udp_send(dip, dport, sport, pay, len, wire.txf + NET_TX_PAY_OFF, &flen);
                        net_in_slot_done(slot);
                        if (rc != 0)
                        {
                            /* ARP miss (-1) or oversize (-2, unreachable
                             * by the len bound): fail closed, no park --
                             * the single park slot belongs to the RX
                             * loopback path below, never to RPC. */
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                        else if (net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen) != 0)
                        {
                            /* Driver submit/completion failure: UDP has
                             * no retry or park here, so the datagram is
                             * gone -- answer S_ERR rather than a
                             * success-without-effect. (TCP stays S_OK on
                             * a TX miss: its segment is parked and the
                             * retry poll resends it.) */
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                        else
                        {
                            net_rpc_reply(snd, (uint64_t)S_OK, 0);
                        }
                    }
                }

#endif /* NET_V2_MAIN_RPC_SEND_H */
