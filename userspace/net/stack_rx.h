/*
 * stack_rx.h - Ethernet/IP receive dispatch and UDP queueing.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_RX_H
#define STACK_RX_H

int net_stack_rx(const uint8_t *f, unsigned long len)
{
    int c;
    unsigned ihl, off;
    uint16_t tot, ulen;
    uint32_t sip, dip;
    unsigned long plen;
    unsigned idx, i;
    if (!net_stack_up)
        return NET_CLASS_DROP;
    if (!f)
        return NET_CLASS_DROP;
    if (len > (unsigned long)ETH_FRAME_MAX)
        return NET_CLASS_DROP;
    c = net_classify(f, len);
    if (c == NET_CLASS_ARP)
    {
        net_arp_learn(f, len);
        return c;
    }
    /* Single IPv4 wire-acceptance gate for every IP class (TCP/UDP/ICMP):
     * header checksum, TTL, fragmentation/reserved flag, zero addresses,
     * and total-length coherence (ip_rx_ok, ip.h). Classify above stays a
     * shape check, so a bad-checksum or fragment frame reaches here with
     * a plausible class and is dropped once, centrally, instead of being
     * re-litigated per protocol. (Coordinator decision: A1 proposed this
     * gate to the TCP domain; applied here so no protocol can queue bytes
     * from a fragment or a checksum-invalid datagram. All production
     * builders emit TTL 64 / DF / valid checksums.) */
    if (eth_type(f, len) == ETH_TYPE_IPV4 && !ip_rx_ok(f, len))
        return NET_CLASS_DROP;
    if (c == NET_CLASS_TCP)
        return tcp_rx_demux(f, len);
    if (c != NET_CLASS_UDP)
        return c;
    ihl = ip_ihl_bytes(f, len);
    if (!ihl)
        return NET_CLASS_DROP;
    off = ETH_HDR_LEN + ihl;
    tot = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
    if ((unsigned long)ETH_HDR_LEN + (unsigned long)tot > len)
        return NET_CLASS_DROP;
    if (tot < ihl)
        return NET_CLASS_DROP;
    ulen = (uint16_t)(((unsigned)f[off + 4] << 8) | (unsigned)f[off + 5]);
    if (ulen < UDP_HDR_LEN)
        return NET_CLASS_DROP;
    if ((unsigned long)off + (unsigned long)ulen > len)
        return NET_CLASS_DROP;
    if ((unsigned)tot - ihl < (unsigned)ulen)
        return NET_CLASS_DROP;
    /* IP header checksum already verified by the ip_rx_ok gate above. */
    sip = stack_ip_at(f, ETH_HDR_LEN + 12);
    dip = stack_ip_at(f, ETH_HDR_LEN + 16);
    /* RFC 768: a zero checksum means the sender did not compute one, and
     * an IPv4 receiver must accept it. Verifying the all-zero field would
     * otherwise mix the pseudo-header into a non-zero result and drop
     * valid datagrams. */
    if ((f[off + 6] != 0 || f[off + 7] != 0) &&
        net_udp_checksum(sip, dip, f + off, ulen) != 0)
        return NET_CLASS_DROP;
    plen = (unsigned long)ulen - (unsigned long)UDP_HDR_LEN;
    if (plen > (unsigned long)NET_UDP_MAX_PAYLOAD)
        return NET_CLASS_DROP;
    if (s_qcount >= NET_UDP_QDEPTH)
        return NET_CLASS_UDP;
    idx = (s_qhead + s_qcount) % NET_UDP_QDEPTH;
    /* Fill slot atomically before incrementing count to avoid race
     * with concurrent net_udp_recv_from shifts (single-threaded
     * net ELF, but defense-in-depth for future expansion). */
    s_q[idx].src_ip = sip;
    s_q[idx].src_port = (uint16_t)(((unsigned)f[off] << 8) | (unsigned)f[off + 1]);
    s_q[idx].dst_port = (uint16_t)(((unsigned)f[off + 2] << 8) | (unsigned)f[off + 3]);
    s_q[idx].len = plen;
    for (i = 0; i < (unsigned)plen; i++)
        s_q[idx].payload[i] = f[off + UDP_HDR_LEN + i];
    /* Memory barrier to ensure slot is visible before count increment */
    __asm__ volatile("" ::: "memory");
    s_qcount++;
    return NET_CLASS_UDP;
}

#endif /* STACK_RX_H */
