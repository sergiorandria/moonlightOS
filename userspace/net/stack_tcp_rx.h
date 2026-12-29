/*
 * stack_tcp_rx.h - TCP receive demux and stream queueing.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_TCP_RX_H
#define STACK_TCP_RX_H

/* TCP branch of net_stack_rx: validate, demux by dport, and queue
 * in-order stream bytes (see the state comment above). The TCP segment
 * length comes from the IP total (tot - ihl), not the wire length, so
 * Ethernet-padded frames (e.g. 54B pure ACKs padded to 60B) still
 * checksum over exactly the bytes the peer sent. */
static int tcp_rx_demux(const uint8_t *f, unsigned long len)
{
    unsigned ihl, off, doff;
    uint16_t tot;
    uint32_t sip, dip;
    unsigned long seglen, plen;
    uint16_t sport, dport;
    unsigned flags;
    uint32_t seq;
    int sid;
    struct net_tcp_conn *t;
    unsigned idx, i;
    ihl = ip_ihl_bytes(f, len);
    if (!ihl)
        return NET_CLASS_DROP;
    off = ETH_HDR_LEN + ihl;
    tot = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
    if ((unsigned long)ETH_HDR_LEN + (unsigned long)tot > len)
        return NET_CLASS_DROP;
    if (tot < ihl)
        return NET_CLASS_DROP;
    doff = (unsigned)(f[off + 12] >> 4) * 4u;
    if (doff < TCP_HDR_MIN)
        return NET_CLASS_DROP;
    if ((unsigned long)off + (unsigned long)doff > len)
        return NET_CLASS_DROP;
    if ((unsigned)tot - ihl < doff)
        return NET_CLASS_DROP;
    if (net_ip_checksum(f + ETH_HDR_LEN, ihl) != 0)
        return NET_CLASS_DROP;
    sip = stack_ip_at(f, ETH_HDR_LEN + 12);
    dip = stack_ip_at(f, ETH_HDR_LEN + 16);
    if (dip != (uint32_t)NET_IP_SELF)
        return NET_CLASS_DROP; /* misdirected segment: never queued or ACKed */
    seglen = (unsigned long)tot - (unsigned long)ihl;
    if ((unsigned long)off + seglen > len)
        return NET_CLASS_DROP;
    if (net_tcp_checksum(sip, dip, f + off, (unsigned)seglen) != 0)
        return NET_CLASS_DROP;
    sport = (uint16_t)(((unsigned)f[off] << 8) | (unsigned)f[off + 1]);
    dport = (uint16_t)(((unsigned)f[off + 2] << 8) | (unsigned)f[off + 3]);
    flags = (unsigned)(f[off + 13] & 0x3Fu);
    seq = (uint32_t)(((uint32_t)f[off + 4] << 24) | ((uint32_t)f[off + 5] << 16) |
                     ((uint32_t)f[off + 6] << 8) | (uint32_t)f[off + 7]);
    sid = net_sock_demux(dport);
    t = net_sock_tcp(sid);
    if (!t)
        return NET_CLASS_TCP; /* unbound port: silent drop */
    if (t->state != NET_TCP_ESTABLISHED)
        return NET_CLASS_TCP; /* handshake/RST leg owns it (seam) */
    if (flags & (unsigned)(TCP_SYN | TCP_RST))
        return NET_CLASS_TCP; /* seam owns control flags */
    if (sport != t->rport || sip != t->rip)
        return NET_CLASS_TCP; /* spoof/foreign: silent drop */
    plen = seglen - (unsigned long)doff;
    if (plen == 0)
        return NET_CLASS_TCP; /* pure ACK or header-only FIN: seam owns */
    if ((flags & (unsigned)TCP_FIN) && plen > (unsigned long)TCP_RX_SEG_MAX)
        return NET_CLASS_TCP; /* jumbo FIN: close wins over pathological bytes (legacy) */
    {
        /* Overlap trim: a retransmit straddling rcv_nxt (head already
         * received, tail new) queues only its new suffix, in order. A
         * segment ending at or below rcv_nxt is a pure duplicate. A
         * segment starting past rcv_nxt is a gap. Wrap-safe signed
         * differences (plen <= 65535 by IP total length). */
        int32_t sdiff = (int32_t)(seq - t->rcv_nxt);
        unsigned long skip = 0;
        if (sdiff < 0)
        {
            unsigned long back = (unsigned long)(-(int32_t)sdiff);
            if (back >= plen)
            {
                tcp_ack_build(t, f, dport); /* pure duplicate: duplicate ACK */
                return NET_CLASS_TCP;
            }
            skip = back;
        }
        else if (sdiff > 0)
        {
            tcp_ack_build(t, f, dport); /* gap: duplicate ACK, no queueing */
            return NET_CLASS_TCP;
        }
        if (plen - skip > (unsigned long)TCP_RX_SEG_MAX)
        {
            tcp_ack_build(t, f, dport); /* oversize tail: duplicate ACK */
            return NET_CLASS_TCP;
        }
        /* Spool block below consumes [skip, plen) of the payload. */
        {
            unsigned long seg_off = skip;
            unsigned long need = (plen - skip + TCP_MSS_DEFAULT - 1u) / TCP_MSS_DEFAULT;
            if (need > (unsigned long)NET_TCP_QDEPTH - (unsigned long)s_tqcount)
            {
                tcp_ack_build(t, f, dport); /* no room: drop newest, still ACK */
                if (flags & (unsigned)TCP_FIN)
                    return NET_CLASS_DROP; /* no room for FIN bytes: whole segment
                                            * waits for retransmit (never close
                                            * without its data) */
                return NET_CLASS_TCP;
            }
            while (seg_off < plen)
            {
                unsigned long chunk = plen - seg_off;
                if (chunk > (unsigned long)TCP_MSS_DEFAULT)
                    chunk = (unsigned long)TCP_MSS_DEFAULT;
                idx = (s_tqhead + s_tqcount) % NET_TCP_QDEPTH;
                s_tq[idx].src_ip = sip;
                s_tq[idx].src_port = sport;
                s_tq[idx].dst_port = dport;
                s_tq[idx].len = chunk;
                for (i = 0; i < (unsigned)chunk; i++) /* bound: 536 */
                    s_tq[idx].payload[i] = f[off + doff + seg_off + i];
                __asm__ volatile("" ::: "memory");
                s_tqcount++;
                seg_off += chunk;
                t->rcv_nxt += (uint32_t)chunk;
            }
        }
        if (flags & (unsigned)TCP_FIN)
            return NET_CLASS_TCP; /* piggyback queued: the seam completes the close */
        tcp_ack_build(t, f, dport);
        return NET_CLASS_TCP;
    }
}

#endif /* STACK_TCP_RX_H */
