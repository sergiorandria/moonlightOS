/*
 * sock_tcp_retry.h - retry arm, covering-ACK disarm and due check.
 *
 * Verbatim split from sock.c; included only by sock.c (and host tests
 * that include sock.c directly). Not standalone: shares socket/TCB
 * tables and helpers defined in earlier unity headers.
 */
#ifndef SOCK_TCP_RETRY_H
#define SOCK_TCP_RETRY_H

/* Bound socket id for table slot s, or -1 when the slot is free, out of
 * range, or its socket closed (Task 2: lets the v2_main loop iterate all
 * 4 entries per pass instead of the first bound entry only). */
int net_sock_tcp_slot_sid(int s)
{
    int sid;
    if (s < 0 || s >= NET_TCP_MAX)
        return -1;
    sid = net_tcb_sock[s];
    if (sid < 0 || sid >= NET_SOCK_MAX)
        return -1;
    if (!net_socks[sid].used)
        return -1;
    if (net_socks[sid].kind != NET_SOCK_TCP)
        return -1;
    return sid;
}

/* Arm the retry deadline after the TX pass transmits the parked frame
 * (design Sec 2, RFC 793 section 3.7: the tcp.h convention is that builds
 * leave the deadline unarmed and the TX pass arms it). Applies to any live
 * state (SYN_SENT SYN, ESTABLISHED PSH, FIN_WAIT/LAST_ACK FIN); the count
 * is left alone (builds zero it for a fresh budget, the poll below
 * advances it on resend), so re-arming an already-armed frame only moves
 * the deadline. Returns 0 on arming, -1 when unbound, CLOSED, or nothing
 * is parked. */
int net_sock_tcp_retry_arm(int id, uint64_t now, uint64_t spacing)
{
    int slot;
    struct net_tcp_conn *c = net_sock_tcp(id);
    if (!c)
        return -1;
    if (c->state == NET_TCP_CLOSED)
        return -1;
    slot = tcb_slot_of(c);
    if (slot < 0)
        return -1;
    if (net_tcp_tx_len[slot] == 0)
        return -1;
    /* Deadline from the measured RTO once sampled, else caller spacing.
     * seg_sent stamps the (re)send for the RTT sample at ACK time;
     * dupacks restarts for the newly parked segment. */
    c->seg_sent = now;
    c->dupacks = 0u;
    c->retry_deadline = now + (c->rto != 0u ? c->rto : spacing);
    return 0;
}

/* Covering-ACK disarm (RFC 793 section 3.7: ACKed data stops retransmit).
 * Single-flight stop-and-wait: exactly one segment is ever outstanding,
 * so an ack equal to snd_nxt covers it fully and disarms. ESTABLISHED
 * only: FIN_WAIT/LAST_ACK ACKs close via the tcp.h input leg, never
 * disarmed here. Returns 1 on disarm, 0 when untouched, -1 when unbound. */
/* Covering-ACK disarm with peer + window validation (RFC 793: only the
 * peer's ACK may stop retransmit). Returns 1 on disarm, 0 when untouched
 * (stale ACK, wrong peer, disarmed, non-ESTABLISHED), -2 on future ACK
 * (ack past snd_nxt: explicitly rejected, never disarms), -1 unbound. */
int net_sock_tcp_ack_cover_w(int id, uint32_t ack, uint32_t sip, uint16_t sport, uint16_t wnd, uint64_t now,
                             uint64_t spacing)
{
    struct net_tcp_conn *c = net_sock_tcp(id);
    int armed;
    int is_dup;
    if (!c)
        return -1;
    if (c->state != NET_TCP_ESTABLISHED)
        return 0;
    if (sip != c->rip || sport != c->rport)
        return 0; /* spoofed/forged peer: never disarms, window unlearned */
    if ((int32_t)(ack - c->snd_nxt) > 0)
        return -2; /* future ACK: explicitly rejected, still armed */
    if ((int32_t)(ack - c->snd_una) < 0)
        return 0; /* stale ACK: no una/window update from replayed segments */
    armed = (c->retry_deadline != 0u);
    is_dup = (ack == c->snd_una && ack != c->snd_nxt);
    c->snd_una = ack; /* partial ACKs advance the una edge mid-segment */
    c->snd_wnd = wnd;
    if (!armed)
        return 0;
    if (ack == c->snd_nxt)
    {
        /* Covering ACK: RTT sample (RFC 6298 SRTT/RTTVAR/RTO), Karn rule -
         * a retransmitted segment (retry_count > 0) never samples. The
         * sample is measured from seg_sent at arm/last-resend time, and
         * RTO is clamped to [spacing/10, spacing*30] when the caller
         * passes a spacing (200ms..60s at the usual 2s spacing). */
        if (now != 0u && c->seg_sent != 0u && c->retry_count == 0u && now >= c->seg_sent)
        {
            uint64_t r = now - c->seg_sent;
            if (c->srtt == 0u)
            {
                c->srtt = r;
                c->rttvar = r / 2u;
            }
            else
            {
                uint64_t err = (r >= c->srtt) ? (r - c->srtt) : (c->srtt - r);
                c->srtt = (r >= c->srtt) ? c->srtt + err / 8u : c->srtt - err / 8u;
                c->rttvar = (err >= c->rttvar) ? c->rttvar + (err - c->rttvar) / 4u
                                               : c->rttvar - (c->rttvar - err) / 4u;
            }
            {
                uint64_t nrto = c->srtt + 4u * c->rttvar;
                if (spacing != 0u && nrto < spacing / 10u)
                    nrto = spacing / 10u;
                if (spacing != 0u && nrto > spacing * 30u)
                    nrto = spacing * 30u;
                c->rto = nrto;
            }
        }
        c->dupacks = 0u;
        c->retry_deadline = 0u;
        c->retry_count = 0u;
        return 1;
    }
    /* Duplicate ACK (ack == snd_una before this update, segment still
     * outstanding): count it; at 3 the parked segment becomes due
     * immediately, so the next retry poll resends without waiting for
     * the RTO (fast retransmit in stop-and-wait shape). A partial
     * advance (old snd_una < ack < snd_nxt) resets the count: new
     * information arrived. */
    if (is_dup)
    {
        c->dupacks++;
        if (c->dupacks >= 3u && c->seg_sent != 0u)
            c->retry_deadline = c->seg_sent; /* due at next poll */
    }
    else
    {
        c->dupacks = 0u;
    }
    return 0;
}

/* Legacy window-less shape: same disarm contract, window left as-is. */
int net_sock_tcp_ack_cover(int id, uint32_t ack, uint32_t sip, uint16_t sport)
{
    struct net_tcp_conn *c = net_sock_tcp(id);
    if (!c)
        return -1;
    return net_sock_tcp_ack_cover_w(id, ack, sip, sport, c->snd_wnd, 0u, 0u);
}

/* Per-entry retry due check (Task 2, design Sec 2, RFC 793 section
 * 3.7: the loop runs this for every entry on the same pass that pumps
 * RX, 4 x the old bounded cost). Wrap-safe unsigned compare, as the
 * waiter expiry. On a due expiry with budget left the entry's parked
 * frame is resent verbatim (bytes untouched, snd_nxt holds) and the
 * deadline re-arms; on the 5th due expiry (count already at
 * NET_TCP_RETRY_MAX - 1) the entry RST-aborts to CLOSED with a
 * header-only RST|ACK parked in its own slot for the wire pass, the
 * retry state disarms, and that entry's socket waiter (if armed) is
 * captured for the caller's single S_ERR wake and cleared. A TIME_WAIT
 * linger never resends: past its deadline (wrap-safe compare) the entry
 * falls to CLOSED
 * with the retry disarmed (return 0, outs zeroed), freeing the port for
 * rebind; the socket stays open for an explicit close and no waiter
 * wakes (the entry wake is Task 3). Returns 0 (nothing due),
 * 1 (resend: transmit net_sock_tcp_tx_for verbatim), or 2 (abort:
 * transmit the parked RST, ASEND S_ERR once iff *waiter_out). Both
 * out-params are always written (0 on 0/1) and tolerate NULL. */
int net_sock_tcp_retry_poll_one(int id, uint64_t now, uint64_t spacing, unsigned *owner_out, int *waiter_out)
{
    struct net_tcp_conn *c;
    int slot;
    unsigned long rstlen = 0;
    if (owner_out)
        *owner_out = 0;
    if (waiter_out)
        *waiter_out = 0;
    c = net_sock_tcp(id);
    if (!c || c->state == NET_TCP_CLOSED)
        return 0;
    slot = tcb_slot_of(c);
    if (slot < 0)
        return 0;
    if (c->state == NET_TCP_TIME_WAIT)
    {
        /* Linger expiry (design Sec 3): no retransmits run in TIME_WAIT.
         * One tick before the deadline holds; at the deadline the TCB
         * falls to CLOSED (wrap-safe compare), freeing the port. */
        if ((int64_t)(now - c->retry_deadline) < 0)
            return 0;
        c->state = NET_TCP_CLOSED;
        c->retry_deadline = 0u;
        c->retry_count = 0u;
        return 0;
    }
    if (c->retry_deadline == 0u)
        return 0;
    if (net_tcp_tx_len[slot] == 0)
    {
        /* Defensive: armed with nothing parked (unreachable via the seam
         * above); disarm rather than spin. */
        c->retry_deadline = 0u;
        c->retry_count = 0u;
        return 0;
    }
    if ((int64_t)(now - c->retry_deadline) < 0)
        return 0;
    if (c->retry_count < NET_TCP_RETRY_MAX - 1u)
    {
        c->retry_count++;
        /* Exponential backoff on the measured RTO (doubled per retry,
         * capped at 30x caller spacing = 60s at the usual 2s spacing);
         * unsampled connections keep the caller spacing. */
        if (c->rto != 0u)
        {
            uint64_t capped = c->rto * 2u;
            if (spacing != 0u && capped > spacing * 30u)
                capped = spacing * 30u;
            c->rto = capped;
        }
        c->seg_sent = now;
        c->dupacks = 0u;
        c->retry_deadline = now + (c->rto != 0u ? c->rto : spacing);
        return 1;
    }
    if (tcp_rst_build(c, net_tcp_tx[slot], &rstlen) == 0)
        net_tcp_tx_len[slot] = rstlen;
    else
        net_tcp_tx_len[slot] = 0; /* ARP miss: abort the state, send nothing */
    c->state = NET_TCP_CLOSED;
    c->retry_deadline = 0u;
    c->retry_count = 0u;
    if (id >= 0 && id < NET_SOCK_MAX && net_waiters[id].armed)
    {
        if (owner_out)
            *owner_out = net_waiters[id].owner;
        if (waiter_out)
            *waiter_out = 1;
        net_waiter_clear(id);
    }
    return 2;
}

/* Legacy per-pass poll shape: runs the per-entry check over all 4 table
 * entries in table order and reports the first due entry (same 0/1/2
 * contract, outs for that entry). Single-entry callers behave exactly
 * as before; multi-entry callers needing every due entry in one pass
 * (the v2_main loop) iterate net_sock_tcp_slot_sid + poll_one instead. */
int net_sock_tcp_retry_poll(uint64_t now, uint64_t spacing, unsigned *owner_out, int *waiter_out)
{
    int i;
    if (owner_out)
        *owner_out = 0;
    if (waiter_out)
        *waiter_out = 0;
    for (i = 0; i < NET_TCP_MAX; i++) /* bound: 4 */
    {
        int sid = net_sock_tcp_slot_sid(i);
        unsigned o = 0;
        int w = 0;
        int trc;
        if (sid < 0)
            continue;
        trc = net_sock_tcp_retry_poll_one(sid, now, spacing, &o, &w);
        if (trc != 0)
        {
            if (owner_out)
                *owner_out = o;
            if (waiter_out)
                *waiter_out = w;
            return trc;
        }
    }
    return 0;
}

#endif /* SOCK_TCP_RETRY_H */
