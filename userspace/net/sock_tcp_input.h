/*
 * sock_tcp_input.h - active open, TIME_WAIT re-ACK and handshake/data input.
 *
 * Verbatim split from sock.c; included only by sock.c (and host tests
 * that include sock.c directly). Not standalone: shares socket/TCB
 * tables and helpers defined in earlier unity headers.
 */
#ifndef SOCK_TCP_INPUT_H
#define SOCK_TCP_INPUT_H

/* Active open through the bind: builds the SYN with the socket's bound
 * port as lport (MSS 536 + ISS flow through tcp.h: the same SYN the boot
 * proof emits, with the caller-supplied ISS source). */
int net_sock_tcp_syn(int id, const uint8_t *dmac, uint32_t rip, uint16_t rport, uint32_t iss, uint8_t *out,
                     unsigned long *outlen)
{
    uint16_t lport;
    struct net_tcp_conn *c = net_sock_tcp(id);
    if (!c)
        return -1;
    if (c->state != NET_TCP_CLOSED)
        return -1; /* active open only from CLOSED: never clobber a live TCB */
    lport = net_socks[id].port;
    return net_tcp_syn(c, dmac, rip, rport, lport, iss, out, outlen);
}

/* TIME_WAIT duplicate-ACK (design Sec 2, RFC 793 section 3.5): a valid
 * duplicate data segment (payload present) or FIN arriving while already
 * lingering parks a pure re-ACK (returns 1, byte-identical to the entry
 * ACK via tcp_park_ack) with state, sequence, and retry held -- never a
 * re-close, re-delivery, or re-arm. Bare ACKs (covering-ACK retransmits)
 * and anything failing the peer/port/checksum gates drop (returns 0).
 * RST never reaches here (tcp.h aborts to CLOSED first). */
static int net_sock_tw_ack(const struct net_tcp_conn *c, const uint8_t *f, unsigned long len, uint8_t *out,
                           unsigned long *outlen)
{
    unsigned ihl, off, doff, flags, seglen;
    uint32_t sip;
    unsigned long pay;
    if (!c || !f || !out || !outlen)
        return 0;
    if (!tcp_hdr_ok(f, len))
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = (unsigned)ETH_HDR_LEN + ihl;
    sip = (uint32_t)(((uint32_t)f[ETH_HDR_LEN + 12] << 24) | ((uint32_t)f[ETH_HDR_LEN + 13] << 16) |
                     ((uint32_t)f[ETH_HDR_LEN + 14] << 8) | (uint32_t)f[ETH_HDR_LEN + 15]);
    if (sip != c->rip)
        return 0;
    if ((((uint32_t)f[ETH_HDR_LEN + 16] << 24) | ((uint32_t)f[ETH_HDR_LEN + 17] << 16) |
         ((uint32_t)f[ETH_HDR_LEN + 18] << 8) | (uint32_t)f[ETH_HDR_LEN + 19]) !=
        (uint32_t)NET_IP_SELF)
        return 0;
    if (f[off] != (uint8_t)(c->rport >> 8) || f[off + 1] != (uint8_t)c->rport)
        return 0;
    if (f[off + 2] != (uint8_t)(c->lport >> 8) || f[off + 3] != (uint8_t)c->lport)
        return 0;
    if (net_ip_checksum(f + ETH_HDR_LEN, ihl) != 0)
        return 0;
    seglen = tcp_seg_len(f, len);
    if (!seglen || net_tcp_checksum(sip, (uint32_t)NET_IP_SELF, f + off, seglen) != 0)
        return 0;
    flags = (unsigned)f[off + 13];
    if (flags & (unsigned)TCP_RST)
        return 0;
    doff = (unsigned)(f[off + 12] >> 4) * 4u;
    pay = (unsigned long)seglen - (unsigned long)doff;
    if (!(flags & (unsigned)TCP_FIN) && pay == 0)
        return 0;
    {
        /* Only an already-received duplicate earns the re-ACK: seq at or
         * below rcv_nxt whose end does not pass rcv_nxt (the lone
         * exception is the active-close FIN, whose seq sits exactly at
         * rcv_nxt because that leg never consumed the FIN into rcv_nxt).
         * A future/garbage seq drops silently with TIME_WAIT held. */
        uint32_t seq = (uint32_t)(((uint32_t)f[off + 4] << 24) | ((uint32_t)f[off + 5] << 16) |
                                  ((uint32_t)f[off + 6] << 8) | (uint32_t)f[off + 7]);
        int32_t sdiff = (int32_t)(seq - c->rcv_nxt);
        int32_t ediff = (int32_t)((seq + (uint32_t)pay + ((flags & (unsigned)TCP_FIN) ? 1u : 0u)) - c->rcv_nxt);
        if (sdiff > 0)
            return 0;
        if (ediff > 0 && !((flags & (unsigned)TCP_FIN) && pay == 0 && sdiff == 0))
            return 0;
    }
    tcp_park_ack(c, f, sip, out, outlen);
    return 1;
}

/* Handshake/data input through the bind: feeds one RX frame to the bound
 * TCB (SYN-ACK check + RST abort live in tcp.h). An abort back to CLOSED
 * disarms the socket's waiter, so no waiter is left armed on a dead
 * connection. A passive-close entry to CLOSE_WAIT parks the FIN-ACK
 * (rc 1) with the retry budget and waiter untouched, so bytes queued
 * before the FIN still drain. A LAST_ACK covering ACK or FIN_WAIT
 * covering ACK/FIN enters TIME_WAIT (rc 0, no reply frame) with the
 * linger stamped (now + NET_TCP_TIME_WAIT_TICKS) and the waiter held
 * armed across entry (the loop wakes it once, Task 3); a stale ACK
 * holds LAST_ACK/FIN_WAIT with the FIN retry untouched. A duplicate
 * data/FIN arriving while already lingering parks a re-ACK (rc 1) with
 * state, sequence, and retry held; a bare ACK retransmit drops (rc 0).
 * Returns net_tcp_input_at's 1 (ACK emitted) / 0 (drop). The legacy
 * net_sock_tcp_input wrapper passes now = 0 (baseline stamp); the loop
 * threads u_rdtime() through net_sock_tcp_input_at (Task 2). */
int net_sock_tcp_input_at(int id, const uint8_t *f, unsigned long len, uint8_t *out, unsigned long *outlen,
                          uint64_t now)
{
    int rc;
    int was_syn_sent;
    int was_time_wait;
    struct net_tcp_conn *c = net_sock_tcp(id);
    if (!c)
        return -1;
    was_syn_sent = (c->state == NET_TCP_SYN_SENT);
    was_time_wait = (c->state == NET_TCP_TIME_WAIT);
    rc = net_tcp_input_at(c, f, len, out, outlen, now);
    if (rc == 1 && was_syn_sent)
    {
        /* SYN-ACK accepted (SYN_SENT -> ESTABLISHED): the SYN retry budget
         * is spent, so the fresh connection starts disarmed. Gated on the
         * prior state, not just rc: the seam also routes FIN_WAIT inputs
         * (v2_main non-ESTABLISHED leg), and a future 1-return from any
         * other state (Task 3 peer-ACK close) must leave that state's
         * retry budget alone. The CLOSED abort below already disarmed via
         * tcp.h; only handshake success needs this. */
        c->retry_deadline = 0u;
        c->retry_count = 0u;
    }
    if (c->state == NET_TCP_CLOSED)
        net_waiter_clear(id);
    if (rc == 0 && was_time_wait && c->state == NET_TCP_TIME_WAIT)
    {
        /* Already lingering when the frame arrived (the closing frame
         * itself keeps the bare-close rc 0): duplicate data/FIN re-ACKs. */
        rc = net_sock_tw_ack(c, f, len, out, outlen);
    }
    return rc;
}

/* Legacy input (no clock): linger stamps relative to 0. Kept so the
 * loop and older vectors compile unchanged until Task 2 threads
 * u_rdtime() through net_sock_tcp_input_at. */
int net_sock_tcp_input(int id, const uint8_t *f, unsigned long len, uint8_t *out, unsigned long *outlen)
{
    return net_sock_tcp_input_at(id, f, len, out, outlen, 0u);
}

#endif /* SOCK_TCP_INPUT_H */
