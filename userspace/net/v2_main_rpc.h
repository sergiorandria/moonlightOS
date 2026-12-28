/*
 * v2_main_rpc.h - queued firewall/socket RPC dispatch chain.
 *
 * Verbatim loop-body fragment from v2_main.c; included inside net_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef NET_V2_MAIN_RPC_H
#define NET_V2_MAIN_RPC_H

        /* Queued firewall message. V2_WAIT reports 0x10 without consuming,
         * so this u_recv takes without blocking. The T_FWD audit logic is
         * the unchanged phase-1 block, only nested under the bit (early
         * drops fold into the nesting instead of continue, so the RX drain
         * below still runs every iteration). */
        if (bits & NET_MSG_BIT)
        {
            uint64_t buf[4];
            unsigned long snd = 0;
            unsigned long sqb = 0;
            unsigned long ovf = 0;
            long n = u_recv(6, buf, 4, &snd, &sqb, &ovf);

            /* Tag demultiplex beside T_FWD. Only a full T_FWD from the
             * firewall qube enters the audit block below (byte-unchanged);
             * S_OPEN/S_SEND/S_TRYRECV/S_RECV/S_CLOSE chain after it. Everything
             * else (short takes, unknown tags, unprivileged senders) is a
             * silent drop: no reply is ever sent. */
            if (n >= 4 && (unsigned long)buf[0] == (unsigned long)T_FWD && sqb == (unsigned long)FW_QUBE)
            {
                unsigned long slot = (unsigned long)buf[1];
                unsigned long len = (unsigned long)buf[2];
                uint64_t h = buf[3];
                const uint8_t *pkt;
                uint64_t done[4];
                if (slot < (unsigned long)NET_CAP_SLOTS && len >= 1 && len <= (unsigned long)NET_PKT_MAX)
                {
                    /* Live-grant check: INVALID means no granted cap behind the
                     * announcement (grant-without-announcement race) -> drop. */
                    if (u_invoke(V2_INV_MAP, (long)slot, (long)NET_SCRATCH_MAP_VPN, 0) == 0)
                    {
                        pkt = (const uint8_t *)NET_SCRATCH_VA;
                        if (qube_fnv1a(pkt, len) != h)
                        {
                            net_in_slot_done(slot);
                            /* corrupt/raced bytes: UNMAP + silent drop */
                        }
                        else
                        {
                            u_log_dbg("NET: fwd ok\n");
                            net_in_slot_done(slot);
                            done[0] = (uint64_t)T_DONE;
                            done[1] = (uint64_t)slot;
                            done[2] = 0;
                            done[3] = 0;
                            /* Completion handoff: blocks until the firewall RECVs.
                             * Cross-qube gate needs our QX (Step-5 boot grant); without
                             * it SEND fails INVALID here, fail closed, loop continues. */
                            u_send(5, done, 4);
                        }
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)T_FWD && sqb != (unsigned long)FW_QUBE &&
                     pend_valid && snd == pend_snd)
            {
#include "v2_main_rpc_send.h"
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_STATUS)
            {
                /* S_STATUS: read-only address report for a user-facing client.
                 * No frames, no state change, so any same-qube caller may ask;
                 * S_ERR means the address state was never initialised (the
                 * link never came up and the boot probe parked). */
                if (NET_IP_SELF == 0u)
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                else
                {
                    uint64_t st[4];
                    st[0] = (uint64_t)S_OK;
                    st[1] = (uint64_t)NET_IP_SELF;
                    st[2] = (uint64_t)NET_IP_GW;
                    st[3] = (uint64_t)NET_IP_DNS;
                    u_send(snd, st, 4);
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_PING)
            {
                /* S_PING [S_PING, ip, seq, 0]: one echo round-trip executed
                 * here, because a client compartment has no NIC access. The
                 * handler blocks for at most the shared ~2 s deadline while it
                 * pumps its own RX ring (other queued traffic waits; the
                 * server stays single-threaded by design). One reply per
                 * honored call: S_OK + rtt in milliseconds, or S_ERR + a
                 * distinct code (1 no route, 2 build/tx, 3 timeout) so the
                 * client can print a real reason instead of guessing. */
                uint64_t ipw = buf[1];
                uint64_t seqw = buf[2];
                unsigned long ms = 0;
                int prc;
                if ((ipw >> 32) != 0 || (uint32_t)ipw == 0 || (seqw >> 16) != 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 2);
                }
                else
                {
                    prc = net_ping_once(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done, (uint32_t)ipw,
                                        (uint16_t)seqw, &ms);
                    if (prc == 0)
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)ms);
                    else
                        net_rpc_reply(snd, (uint64_t)S_ERR, (uint64_t)(0 - prc));
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_CONNECT)
            {
                /* S_CONNECT [S_CONNECT, sock, ip, port]: the active open.
                 * Ownership + shape are checked before anything touches the
                 * wire; the handshake itself runs in the server (only the NIC
                 * owner can pump the ring), and S_OK means ESTABLISHED, so the
                 * client's next S_SEND has a live TCB. A refused port leaves
                 * the TCB CLOSED and the client closes the socket. */
                long sid = (long)buf[1];
                uint64_t ipw = buf[2];
                uint64_t ptw = buf[3];
                if (!net_sock_owned(sid, snd) || (ipw >> 32) != 0 || (uint32_t)ipw == 0 || (ptw >> 16) != 0 ||
                    (uint16_t)ptw == 0 || net_socks[(int)sid].kind != (uint8_t)NET_SOCK_TCP)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    int crc = net_tcp_connect_once(&wire, (int)sid, rxcopy, sizeof(rxcopy), &rx_seen,
                                                   (uint32_t)ipw, (uint16_t)ptw);
                    if (crc == 0)
                        net_rpc_reply(snd, (uint64_t)S_OK, 0);
                    else
                        net_rpc_reply(snd, (uint64_t)S_ERR, (uint64_t)(0 - crc));
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_OPEN)
            {
                /* S_OPEN [S_OPEN, kind, port, 0]: UDP or TCP table entry;
                 * duplicate bind and a full fair-share pool fail via
                 * error reply, never a wedge. A TCP open binds the
                 * one table entry (CLOSED until the SYN leg arms it); a
                 * second TCP open while the TCB is live fails closed.
                 * Owner is the kernel-stamped sender tid. */
                uint64_t kind = buf[1];
                uint64_t portw = buf[2];
                int id;
                if ((kind != (uint64_t)NET_SOCK_UDP && kind != (uint64_t)NET_SOCK_TCP) || (portw >> 16) != 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    id = net_sock_open((unsigned)kind, (uint16_t)portw, (unsigned)snd);
                    if (id < 0)
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    else
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)id);
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_SEND)
            {
                /* S_SEND routing phase [S_SEND, sock, ip, port]: validate
                 * ownership now; the payload follows as a T_FWD
                 * announcement (branch above). Exactly one reply. A
                 * single-flight pending held by another sender is kept;
                 * the newcomer gets S_ERR and sends no payload. */
                long sid = (long)buf[1];
                uint64_t ipw = buf[2];
                uint64_t ptw = buf[3];
                if (!net_sock_owned(sid, snd) || (ipw >> 32) != 0 || (uint32_t)ipw == 0 || (ptw >> 16) != 0 ||
                    (uint16_t)ptw == 0)
                {
                    /* Unknown/foreign socket or malformed route: error,
                     * pending untouched, never a wedge. */
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (pend_valid && pend_snd != snd)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    pend_valid = 1;
                    pend_snd = snd;
                    pend_sock = (int)sid;
                    pend_ip = (uint32_t)ipw;
                    pend_port = (uint16_t)ptw;
                    pend_t0 = now;
                    net_rpc_reply(snd, (uint64_t)S_OK, 0);
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_TRYRECV)
            {
                /* S_TRYRECV [S_TRYRECV, sock, 0, 0]: only the owner's own
                 * socket drains, via its bound port (per-socket carve:
                 * foreign datagrams are invisible here). Hit: dequeue into
                 * rxcopy (free for reuse here: the RX block below runs
                 * later in the iteration), stage into the reply frame,
                 * grant it to the client's RSVP slot, answer S_DATA. Miss:
                 * S_EMPTY, no grant touched. The source address has no
                 * room in [S_DATA, len, 0, 0] and is dropped (single-peer
                 * DNS needs none). */
                long sid = (long)buf[1];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (reply_slot < 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    int trunc = 0;
                    long ngot;
                    /* Kind-aware dequeue (Task 3 demux): TCP sockets
                     * read the stream queue, UDP the datagram carve. */
                    if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP)
                        ngot = net_tcp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    else
                        ngot = net_udp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    if (ngot == -(NET_ERR_EMPTY))
                    {
                        net_rpc_reply(snd, (uint64_t)S_EMPTY, 0);
                    }
                    else if (ngot < 0 || trunc)
                    {
                        /* TRUNC is unreachable (1514 cap > 1472 max);
                         * defensive error. */
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                    else if (net_sdata_send(snd, reply_slot, rxcopy, (unsigned long)ngot, 0) != 0)
                    {
                        /* MAP failure (~impossible: our own frame) or
                         * client RSVP slot occupied (protocol violation:
                         * datagram already dequeued, dropped fail-closed). */
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_RECV)
            {
                /* S_RECV [S_RECV, sock, timeout_ticks, 0]: blocking recv.
                 * Owner-checked like TRYRECV. Immediate hit (a datagram
                 * already queued for the socket's bound port) answers
                 * S_DATA at once via rendezvous, waiter never activates.
                 * Miss with timeout 0 is a single no-wait check (S_EMPTY,
                 * never parks). Miss with timeout > 0 arms that socket's
                 * waiter (replacing any prior one) and answers later:
                 * the per-pass match below ASENDs S_DATA on arrival, the
                 * expiry sweep ASENDs S_TIMEOUT. No reply is sent at arm
                 * time: the requester stays RECV-blocked for it. */
                long sid = (long)buf[1];
                uint64_t to = buf[2];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (reply_slot < 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    int trunc = 0;
                    long ngot;
                    /* Kind-aware immediate hit (Task 3 demux): TCP
                     * sockets poll the stream queue, UDP the carve. */
                    if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP)
                        ngot = net_tcp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    else
                        ngot = net_udp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    if (ngot == -(NET_ERR_EMPTY))
                    {
                        struct net_tcp_conn *tw = net_sock_tcp((int)sid);
                        if (tw && tw->state == NET_TCP_TIME_WAIT)
                        {
                            /* Linger (spec Sec 2): waiters never arm in
                             * TIME_WAIT; a drained S_RECV answers S_EMPTY. */
                            net_rpc_reply(snd, (uint64_t)S_EMPTY, 0);
                        }
                        else if (to == 0)
                        {
                            net_rpc_reply(snd, (uint64_t)S_EMPTY, 0);
                        }
                        else if (net_waiter_arm((int)sid, (unsigned)snd, now, to) == 0)
                        {
                            /* Parked: no reply yet (S_DATA/S_TIMEOUT
                             * later). */
                        }
                        else
                        {
                            /* Unreachable (ownership just checked);
                             * defensive error. */
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                    }
                    else if (ngot < 0 || trunc)
                    {
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                    else if (net_sdata_send(snd, reply_slot, rxcopy, (unsigned long)ngot, 0) != 0)
                    {
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_CLOSE)
            {
                /* S_CLOSE [S_CLOSE, sock, 0, 0]: four legs. A TCP socket
                 * in ESTABLISHED closes gracefully (one FIN, FIN_WAIT held,
                 * socket stays open for the RX-leg peer-ACK close); in
                 * CLOSE_WAIT it closes passively (one FIN|ACK, LAST_ACK
                 * held, queued stream bytes still drainable). A TCP
                 * socket already in FIN_WAIT or LAST_ACK answers S_OK
                 * idempotently (no second FIN). Anything else (UDP,
                 * SYN_SENT/CLOSED TCP) takes the abort release: disarm the
                 * socket's waiter, free the entry, and discard only that
                 * socket's queued datagrams / stream bytes (bound-port
                 * drop-if on both queues) so the fair-share pool slot
                 * returns; other sockets' traffic is untouched. */
                long sid = (long)buf[1];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    struct net_tcp_conn *ct = net_sock_tcp((int)sid);
                    if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP && ct != 0 &&
                        (ct->state == NET_TCP_ESTABLISHED || ct->state == NET_TCP_CLOSE_WAIT))
                    {
                        /* Graceful close (slice Sec 2: active on
                         * ESTABLISHED, passive on CLOSE_WAIT): the socket
                         * stays open, so no queue is drained and the waiter
                         * is untouched. A parked unacked segment still owns
                         * the entry's TX slot (fin_close rejects while the
                         * retry is armed), as does an ARP miss: both answer
                         * S_ERR with the connection untouched. Otherwise
                         * the parked FIN transmits now and the retry arms,
                         * mirroring the S_SEND TCP leg above. */
                        const uint8_t *txp;
                        unsigned long flen = 0;
                        unsigned long k;
                        if (net_sock_fin_close((int)sid) != 0)
                        {
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                        else
                        {
                            (void)net_sock_tcp_retry_arm((int)sid, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS);
                            txp = net_sock_tcp_tx_for((int)sid, &flen);
                            if (txp && flen >= 14u && flen <= (unsigned long)NET_PKT_MAX)
                            {
                                for (k = 0; k < flen; k++) /* bound: 1514 */
                                    (wire.txf + NET_TX_PAY_OFF)[k] = txp[k];
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                            }
                            net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                        }
                    }
                    else if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP && ct != 0 &&
                             (ct->state == NET_TCP_FIN_WAIT || ct->state == NET_TCP_LAST_ACK))
                    {
                        /* Idempotent close: already FIN_WAIT/LAST_ACK (a
                         * FIN is in flight or the peer-ACK race is
                         * settling); a repeat S_CLOSE emits no second FIN
                         * and changes nothing. */
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                    }
                    else
                    {
                        unsigned kkind = net_socks[(int)sid].kind;
                        net_drop_port = net_socks[(int)sid].port; /* before close zeroes it */
                        net_waiter_clear((int)sid);
                        net_sock_close((int)sid);
                        if (kkind == (unsigned)NET_SOCK_TCP)
                            net_tcp_drop_if(net_drop_port_eq);
                        else
                            net_udp_drop_if(net_drop_port_eq);
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_ABORT)
            {
                /* S_ABORT [S_ABORT, sock, 0, 0]: abortive close. Exactly
                 * one reply, like every honored tag. The RST is parked and
                 * transmitted BEFORE the entry is released, so the frame is
                 * still addressable through the socket's TX slot; a socket
                 * with no live connection (UDP, CLOSED) simply skips it and
                 * is still released. */
                long sid = (long)buf[1];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    unsigned kkind = net_socks[(int)sid].kind;
                    const uint8_t *txp;
                    unsigned long flen = 0;
                    unsigned long k;
                    if (net_sock_abort((int)sid) == 0)
                    {
                        txp = net_sock_tcp_tx_for((int)sid, &flen);
                        if (txp && flen >= 14u && flen <= (unsigned long)NET_PKT_MAX)
                        {
                            for (k = 0; k < flen; k++) /* bound: 1514 */
                                (wire.txf + NET_TX_PAY_OFF)[k] = txp[k];
                            (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                        }
                    }
                    net_drop_port = net_socks[(int)sid].port; /* before close zeroes it */
                    net_waiter_clear((int)sid);
                    net_sock_close((int)sid);
                    if (kkind == (unsigned)NET_SOCK_TCP)
                        net_tcp_drop_if(net_drop_port_eq);
                    else
                        net_udp_drop_if(net_drop_port_eq);
                    net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                }
            }
            /* else: unknown tag/sender or short take: silent drop. */
        }

#endif /* NET_V2_MAIN_RPC_H */
