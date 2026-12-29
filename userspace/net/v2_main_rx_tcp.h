/*
 * v2_main_rx_tcp.h - TCP RX demux, RST/FIN handling, ACK flush and waiter wake.
 *
 * Verbatim loop-body fragment from v2_main.c; included inside net_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef NET_V2_MAIN_RX_TCP_H
#define NET_V2_MAIN_RX_TCP_H

                    /* Per-entry feed (multi-TCB Task 3 demux): net_stack_rx above
                     * already classified + demuxed by dport -- unbound
                     * ports never queue (silent drop), in-order
                     * ESTABLISHED data is queued with an ACK parked, and
                     * OOO/duplicates park a duplicate ACK. While the TCB
                     * is not ESTABLISHED the handshake/RST/close leg below runs
                     * (SYN-ACK check, RST abort, and FIN_WAIT/LAST_ACK
                     * peer-ACK closes live in tcp.h via the seam, with a
                     * single S_ERR waiter
                     * wake on the way to CLOSED); the ESTABLISHED leg feeds FIN
                     * frames to the seam (passive-close entry to CLOSE_WAIT),
                     * then flushes the parked
                     * ACK and wakes an armed waiter (S_DATA via ASEND on
                     * one dequeue, waiter cleared -- a late duplicate can
                     * never double-reply). An RST abort back to CLOSED
                     * disarms the waiter via the seam; the socket stays
                     * for an explicit close (a CLOSED bind never blocks
                     * the next TCP open). The owning entry is demuxed by
                     * dport (ports are table-unique, so the match is
                     * exact); unbound dports and TCP frames for UDP ports
                     * drop silently here, exactly as the stack left them. */
                    int bs = -1;
                    /* Demux parse, mirrored by the t_loop_feed replicas in
                     * tests/test_tcp.c + tests/test_net_stack.c: keep the
                     * length floor, guard order, and gates identical
                     * across the three sites. */
                    if (pktlen >= 14u + 20u + 14u)
                    {
                        unsigned dihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                        unsigned doff = 14u + dihl;
                        if (dihl >= 20u && pktlen >= (unsigned long)(doff + 4u))
                        {
                            uint16_t dport = (uint16_t)(((unsigned)rxcopy[doff + 2] << 8) | (unsigned)rxcopy[doff + 3]);
                            int dsid = net_sock_demux(dport);
                            if (dsid >= 0 && net_sock_tcp(dsid) != 0)
                                bs = dsid;
                        }
                    }
                    if (bs >= 0)
                    {
                        struct net_tcp_conn *bt = net_sock_tcp(bs);
                        if (bt && bt->state != NET_TCP_ESTABLISHED)
                        {
                            /* TIME_WAIT entry + abort wake (linger Task 3,
                             * slice Sec 2): capture the armed waiter BEFORE
                             * the call (ports are table-unique, so a port
                             * match on the bound socket is exact). A graceful
                             * peer-ACK/FIN-ACK close enters TIME_WAIT holding
                             * the waiter: wake it exactly once with S_ERR via
                             * ASEND (a blocked reader must not hang on a
                             * closed connection) and clear, gated on the
                             * dead-owner check (a waiter whose socket closed
                             * or re-owned since the arm clears without
                             * SENDing); the graceful completion prints the
                             * close here (QEMU proof: the expiry is silent).
                             * The seam's RST abort to CLOSED clears the
                             * waiter; the edge below wakes it if still armed,
                             * staying silent (the boot probe owns
                             * "NET: tcp rst"). */
                            int was_live = (bt->state != NET_TCP_CLOSED);
                            int was_tw = (bt->state == NET_TCP_TIME_WAIT);
                            unsigned wowner = 0;
                            int wcap = (net_waiter_match(bt->lport, &wowner) == bs);
                            unsigned long replen = 0;
                            int trc =
                                net_sock_tcp_input_at(bs, rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen, now);
                            if (trc == 1)
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, replen);
                            if (!was_tw && bt->state == NET_TCP_TIME_WAIT)
                            {
                                /* Linger entry (RFC 793 section 3.5): the
                                 * close completes here; duplicates from here
                                 * re-ACK through the seam above. Entry frames
                                 * are ACK/FIN by construction (RST aborts to
                                 * CLOSED through the seam instead). */
                                u_log_dbg("NET: tcp close\n");
                                if (wcap)
                                {
                                    if (net_owner_live((long)bs, wowner))
                                        net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                    net_waiter_clear(bs);
                                }
                            }
                            if (was_live && bt->state == NET_TCP_CLOSED)
                            {
                                /* RST abort: silent, disarmed by the seam,
                                 * woken here if still armed (defensive: the
                                 * entry branch above normally cleared it, and
                                 * S_RECV never arms in TIME_WAIT). */
                                if (wcap && net_owner_live((long)bs, wowner))
                                    net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                            }
                        }
                        else if (bt)
                        {
                            /* RST-first (slice Sec 2, RFC 793 section 3.5):
                             * an RST arriving in ESTABLISHED must abort at
                             * once, not converge later via retry exhaustion.
                             * Check the flags byte first (bounds-checked,
                             * same pattern as the non-ESTABLISHED leg) and
                             * feed RST frames to the seam: a genuine RST
                             * aborts to CLOSED and disarms the waiter (woken
                             * here exactly once with S_ERR, dead owner
                             * clears without SENDing); a spoofed RST fails
                             * the seam's peer/checksum gates with the state
                             * held. Fall-through below is then a no-op after
                             * a genuine abort (ack_cover rejects
                             * non-ESTABLISHED, no ACK parks for RST frames,
                             * the waiter is cleared) and the normal flow
                             * after a spoofed one. Silent either way (the
                             * boot probe owns "NET: tcp rst"). */
                            {
                                unsigned rihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned roff = 14u + rihl;
                                int is_rst = 0;
                                if (rihl >= 20u && pktlen >= (unsigned long)(roff + 14u) &&
                                    (rxcopy[roff + 13] & (uint8_t)TCP_RST) != 0)
                                    is_rst = 1;
                                if (is_rst)
                                {
                                    int was_live = (bt->state != NET_TCP_CLOSED);
                                    unsigned wowner = 0;
                                    int wcap = (net_waiter_match(bt->lport, &wowner) == bs);
                                    unsigned long replen = 0;
                                    (void)net_sock_tcp_input_at(bs, rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen,
                                                                now);
                                    if (was_live && bt->state == NET_TCP_CLOSED)
                                    {
                                        if (wcap && net_owner_live((long)bs, wowner))
                                            net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                        /* Defensive: the seam clears on
                                         * CLOSED, so this is a no-op today;
                                         * it keeps the loop self-sufficient
                                         * if that contract ever changes. */
                                        net_waiter_clear(bs);
                                    }
                                }
                            }
                            /* Passive-close entry (slice Sec 2, RFC 793 section 3.5):
                             * a FIN arriving in ESTABLISHED belongs to the seam,
                             * not the data queue (stack.c already kept it out of
                             * the stream queue), so feed it via net_sock_tcp_input
                             * like the RST-first path above. An in-order FIN enters
                             * CLOSE_WAIT with a pure ACK parked (trc 1: transmit it
                             * from the TX staging area, which doubles as the seam's
                             * out buffer); an off-window FIN drops with ESTABLISHED
                             * held (trc 0: the cover/flush/waiter flow below runs on
                             * normally). The covering-ACK disarm runs first while
                             * still ESTABLISHED: the seam's FIN leg leaves the retry
                             * alone, and after entry ack_cover would reject as
                             * non-ESTABLISHED, stranding the budget and failing the
                             * app's S_CLOSE. Entry leaves the waiter armed (queued
                             * bytes still drain through the wake block below). */
                            {
                                unsigned fihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned foff = 14u + fihl;
                                int is_fin = 0;
                                if (fihl >= 20u && pktlen >= (unsigned long)(foff + 14u) &&
                                    (rxcopy[foff + 13] & (uint8_t)TCP_FIN) != 0)
                                    is_fin = 1;
                                if (is_fin && bt->state == NET_TCP_ESTABLISHED)
                                {
                                    unsigned long replen = 0;
                                    int trc;
                                    if (pktlen >= (unsigned long)(foff + 12u))
                                    {
                                        uint32_t ftack = (uint32_t)(((uint32_t)rxcopy[foff + 8] << 24) |
                                                                    ((uint32_t)rxcopy[foff + 9] << 16) |
                                                                    ((uint32_t)rxcopy[foff + 10] << 8) |
                                                                    (uint32_t)rxcopy[foff + 11]);
                                        uint16_t fwnd = (pktlen >= (unsigned long)(foff + 16u))
                                                            ? (uint16_t)(((unsigned)rxcopy[foff + 14] << 8) |
                                                                         (unsigned)rxcopy[foff + 15])
                                                            : (uint16_t)TCP_RX_WINDOW;
                                        (void)net_sock_tcp_ack_cover_w(bs, ftack,
                                            stack_ip_at(rxcopy, 14u + 12u),
                                            (uint16_t)(((unsigned)rxcopy[foff] << 8) |
                                                       (unsigned)rxcopy[foff + 1]),
                                            fwnd, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS);
                                    }
                                    trc = net_sock_tcp_input_at(bs, rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen,
                                                                now);
                                    if (trc == 1)
                                        (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, replen);
                                }
                            }
                            /* Covering-ACK disarm (slice Sec 2): the frame's
                             * ack field covers our one outstanding segment
                             * (ack == snd_nxt) iff the peer got it, so the
                             * retry disarms and the connection stops
                             * retransmitting. Parses before the waiter
                             * dequeue below reuses rxcopy as scratch.
                             * FIN_WAIT ACKs are Task 3 (peer-ACK close). */
                            {
                                unsigned tihl0 = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned toff = 14u + tihl0;
                                if (tihl0 >= 20u && pktlen >= (unsigned long)(toff + 12u))
                                {
                                    uint32_t tack =
                                        (uint32_t)(((uint32_t)rxcopy[toff + 8] << 24) |
                                                   ((uint32_t)rxcopy[toff + 9] << 16) |
                                                   ((uint32_t)rxcopy[toff + 10] << 8) | (uint32_t)rxcopy[toff + 11]);
                                    uint16_t twnd = (pktlen >= (unsigned long)(toff + 16u))
                                                        ? (uint16_t)(((unsigned)rxcopy[toff + 14] << 8) |
                                                                     (unsigned)rxcopy[toff + 15])
                                                        : (uint16_t)TCP_RX_WINDOW;
                                    (void)net_sock_tcp_ack_cover_w(bs, tack,
                                            stack_ip_at(rxcopy, 14u + 12u),
                                            (uint16_t)(((unsigned)rxcopy[toff] << 8) |
                                                       (unsigned)rxcopy[toff + 1]),
                                            twnd, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS);
                                }
                            }
                            unsigned long alen = 0;
                            const uint8_t *ackf = 0;
                            unsigned tihl;
                            uint16_t tlocal = 0;
                            {
                                /* Per-dport flush (back-to-back arrivals for
                                 * different ports must not clobber; the
                                 * legacy global readout stays for tests). */
                                unsigned fihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned foff = 14u + fihl;
                                if (fihl >= 20u && pktlen >= (unsigned long)(foff + 4u))
                                    tlocal = (uint16_t)(((unsigned)rxcopy[foff + 2] << 8) |
                                                        (unsigned)rxcopy[foff + 3]);
                                ackf = net_tcp_ack_tx_for(tlocal, &alen);
                            }
                            if (ackf &&
                                alen >=
                                    (unsigned long)ETH_HDR_LEN + (unsigned long)IP_MIN + (unsigned long)TCP_HDR_MIN &&
                                alen <= (unsigned long)NET_PKT_MAX)
                            {
                                unsigned long k;
                                for (k = 0; k < alen; k++) /* bound: 1514 */
                                    (wire.txf + NET_TX_PAY_OFF)[k] = ackf[k];
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, alen);
                            }
                            net_tcp_ack_clear_for(tlocal);
                            /* Waiter wakeup for the new arrival (the UDP
                             * discipline above, TCP queue): an armed
                             * waiter on this frame's port consumes exactly
                             * one queued segment and is cleared. A stale
                             * waiter (socket closed or re-owned since the
                             * arm) is cleared with the segment left
                             * queued, never SENDing. The reply path is
                             * ASEND: even a vanished owner cannot wedge
                             * the loop. */
                            tihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                            if (tihl >= 20u)
                                tlocal = (uint16_t)(((unsigned)rxcopy[14 + tihl + 2] << 8) |
                                                    (unsigned)rxcopy[14 + tihl + 3]);
                            if (tihl >= 20u)
                            {
                                unsigned wowner = 0;
                                int wsid = net_waiter_match_kind(tlocal, (unsigned)NET_SOCK_TCP, &wowner);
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
                                        wgot = net_tcp_recv_from(tlocal, rxcopy, sizeof(rxcopy), 0, 0, &wtrunc);
                                        if (wgot == -(NET_ERR_EMPTY))
                                        {
                                            /* Lost race (queue full dropped
                                             * the arrival): waiter stays
                                             * armed for the next arrival;
                                             * nothing is misdelivered. */
                                        }
                                        else if (wgot >= 0 && !wtrunc)
                                        {
                                            net_waiter_clear(wsid);
                                            if (net_sdata_send((unsigned long)wowner, reply_slot, rxcopy,
                                                               (unsigned long)wgot, 1) != 0)
                                            {
                                                net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                            }
                                        }
                                        else
                                        {
                                            /* TRUNC unreachable (1514 cap >
                                             * 536 max); waiter cleared,
                                             * segment dropped. */
                                            net_waiter_clear(wsid);
                                        }
                                    }
                                }
                            }
                        }
                    }

#endif /* NET_V2_MAIN_RX_TCP_H */
