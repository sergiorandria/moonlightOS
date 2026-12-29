/*
 * sock_tcp_tx.h - send, close, abort and parked-frame accessors.
 *
 * Verbatim split from sock.c; included only by sock.c (and host tests
 * that include sock.c directly). Not standalone: shares socket/TCB
 * tables and helpers defined in earlier unity headers.
 */
#ifndef SOCK_TCP_TX_H
#define SOCK_TCP_TX_H

/* Unified send seam (design Sec 3): UDP keeps the direct path
 * (net_stack_udp_send with the caller's routing; no per-socket route is
 * stored in the table, so this leg stays fail-closed -1 and the v2_main
 * S_SEND payload phase still calls net_stack_udp_send for UDP). TCP
 * requires the bound TCB in ESTABLISHED (ownership is enforced by the
 * RPC layer via net_sock_owned before this seam runs) and a capped
 * payload, then emits one in-order segment into the parked TX frame
 * (copy out via net_sock_tcp_tx_for). S_SEND in CLOSE_WAIT (passive close:
 * the peer is done sending), LAST_ACK, FIN_WAIT, or TIME_WAIT (2MSL
 * linger: no new data while duplicates may still be in flight) answers
 * -1 (S_ERR at the RPC layer) with snd_nxt untouched -- the state gate
 * below is the whole enforcement. Stop-and-wait: a second S_SEND while
 * the retry is armed (one segment already outstanding, covering ACK not
 * yet seen) is rejected, never interleaving bytes; the covering ACK
 * (ack_cover) disarms for the next send. Any gate failure emits nothing.
 * Returns payload bytes accepted, or -1. */
int net_sock_send(int id, const uint8_t *buf, unsigned long len)
{
    unsigned long flen = 0;
    int slot;
    struct net_tcp_conn *c = net_sock_tcp(id);
    if (!c)
        return -1;
    slot = tcb_slot_of(c);
    if (slot < 0)
        return -1;
    if (c->state == NET_TCP_TIME_WAIT)
        return -1; /* linger: no new data, snd_nxt untouched */
    if (c->state != NET_TCP_ESTABLISHED)
        return -1;
    if (c->retry_deadline != 0u)
        return -1;
    if (len < 1 || len > (unsigned long)TCP_MSS_DEFAULT)
        return -1;
    if (tcp_eff_mss(c) == 0u || len > (unsigned long)tcp_eff_mss(c))
        return -1; /* peer MSS (learned at the SYN-ACK leg) caps the segment */
    {
        /* Peer window: bytes in flight (snd_nxt - snd_una) plus this
         * segment must fit the peer's advertised window. Wrap-safe via
         * signed differences (single-flight keeps the span tiny). */
        int32_t avail = (int32_t)c->snd_wnd - (int32_t)(c->snd_nxt - c->snd_una);
        if (avail <= 0 || len > (unsigned long)avail)
            return -1;
    }
    if (!buf)
        return -1;
    if (tcp_data_build(c, buf, len, net_tcp_tx[slot], &flen) != 0)
        return -1;
    net_tcp_tx_len[slot] = flen;
    /* Fresh frame, fresh budget: clear any stale retry state, still
     * unarmed (the TX pass arms the deadline after transmitting, per the
     * tcp.h convention; a covering ACK disarms via ack_cover below). */
    c->retry_deadline = 0u;
    c->retry_count = 0u;
    return (int)len;
}

/* Graceful-close seam (design Sec 2: the S_CLOSE legs the RPC close
 * handler calls instead of the abort release): ESTABLISHED emits one
 * header-only FIN|ACK into the parked TX frame (copy out via
 * net_sock_tcp_tx_for; the retry slice resends it verbatim and arms the
 * deadline on the TX pass, so the deadline stays unarmed here) and
 * enters FIN_WAIT; CLOSE_WAIT (passive close: the peer FIN is already
 * ACKed, our FIN pending) emits the same header-only FIN|ACK and enters
 * LAST_ACK. Both keep the socket open and its entry bound: unrelated
 * sockets keep their own entries and S_SEND stays gated off per entry.
 * A socket already in LAST_ACK answers success at once (idempotent
 * close: no second FIN is parked, snd_nxt holds -- the RPC layer maps
 * this to S_OK, mirroring its FIN_WAIT branch). A parked unacked frame
 * (retry armed by the TX pass) still owns its entry's TX slot, so
 * building FIN here would silently drop data: that close is rejected
 * with -1 and changes nothing (close after the covering ACK disarms, or
 * after exhaustion aborts). Any other gate failure (bad id, unbound,
 * non-TCP, FIN_WAIT/CLOSED / SYN_SENT state, ARP miss) emits nothing and
 * changes nothing. Returns 0 on FIN entry or idempotent LAST_ACK, -1
 * otherwise. */
int net_sock_fin_close(int id)
{
    unsigned long flen = 0;
    int passive = 0;
    int slot;
    struct net_tcp_conn *c = net_sock_tcp(id);
    if (!c)
        return -1;
    slot = tcb_slot_of(c);
    if (slot < 0)
        return -1;
    if (c->state == NET_TCP_LAST_ACK)
        return 0;
    if (c->state == NET_TCP_CLOSE_WAIT)
        passive = 1;
    else if (c->state != NET_TCP_ESTABLISHED)
        return -1;
    if (c->retry_deadline != 0u)
        return -1;
    if (tcp_fin_build(c, net_tcp_tx[slot], &flen) != 0)
        return -1;
    net_tcp_tx_len[slot] = flen;
    c->state = passive ? NET_TCP_LAST_ACK : NET_TCP_FIN_WAIT;
    c->retry_deadline = 0u;
    c->retry_count = 0u;
    return 0;
}

/* Abortive-close seam: build a header-only RST|ACK for this socket's live
 * TCP entry into its own TX slot, so the caller can transmit it and then
 * release the entry with net_sock_close(). Returns 0 when the frame is
 * parked (read it with net_sock_tcp_tx_for), -1 when the socket has no live
 * TCP connection or the RST cannot be built (unknown next hop): the caller
 * still owns the release, it just has nothing to transmit.
 *
 * Why this exists beside the graceful S_CLOSE: a client that has already
 * consumed an authenticated end of stream has nothing to gain from the FIN
 * handshake, and the guest's TIME_WAIT linger keeps both the local port and
 * one of the four TCB slots for 2MSL. The browser fetches repeatedly, so it
 * aborts after the tunnel's empty terminator and takes a fresh ephemeral
 * port each time; a stale duplicate segment then belongs to a port no
 * socket is bound to. Every other client keeps the graceful path. */
int net_sock_abort(int id)
{
    struct net_tcp_conn *c = net_sock_tcp(id);
    int slot;
    unsigned long len = 0;
    if (!c)
        return -1;
    slot = tcb_slot_of(c);
    if (slot < 0)
        return -1;
    if (c->state == NET_TCP_CLOSED)
        return -1;
    if (tcp_rst_build(c, net_tcp_tx[slot], &len) != 0)
        return -1;
    net_tcp_tx_len[slot] = len;
    c->retry_deadline = 0u; /* nothing parked behind the RST */
    c->retry_count = 0u;
    return 0;
}

/* Parked TX frame for one entry (Task 2): sets *len_out and returns
 * that entry's frame bytes, or 0/0 when unbound or nothing was ever
 * emitted there. The wire TX path copies the frame before transmitting. */
const uint8_t *net_sock_tcp_tx_for(int id, unsigned long *len_out)
{
    int slot;
    struct net_tcp_conn *c = net_sock_tcp(id);
    if (!c)
    {
        if (len_out)
            *len_out = 0;
        return 0;
    }
    slot = tcb_slot_of(c);
    if (slot < 0)
    {
        if (len_out)
            *len_out = 0;
        return 0;
    }
    if (len_out)
        *len_out = net_tcp_tx_len[slot];
    return net_tcp_tx_len[slot] ? net_tcp_tx[slot] : 0;
}

/* Legacy parked-frame shape: the first bound entry's frame, or 0/0 when
 * no TCP entry is live. Single-entry callers behave exactly as before. */
const uint8_t *net_sock_tcp_tx(unsigned long *len_out)
{
    return net_sock_tcp_tx_for(net_sock_tcp_bound(), len_out);
}

#endif /* SOCK_TCP_TX_H */
