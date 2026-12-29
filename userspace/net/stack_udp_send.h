/*
 * stack_udp_send.h - UDP frame builder and sender.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 *
 * Contract (net_stack_udp_send): builds one Ethernet/IPv4/UDP frame in
 * frame_out (caller guarantees ETH_FRAME_MAX bytes) and reports its
 * length in *frame_len. Returns 0 on success, -1 when no next hop is
 * known (own ARP entry and gateway both miss; the caller may retry
 * after an ARP exchange or park the datagram), -2 on invalid arguments
 * (NULL output, NULL payload with len > 0, dst_ip 0, dst_port 0, or
 * len > NET_UDP_MAX_PAYLOAD). A zero-length payload (NULL allowed) is
 * a valid empty datagram. The UDP checksum is always computed; a zero
 * result is encoded as 0xFFFF (RFC 768). UDP here is fire-and-forget:
 * no retransmission, no ordering, no delivery guarantee - failures are
 * the explicit -1/-2 returns, never a silently queued retry.
 */
#ifndef STACK_UDP_SEND_H
#define STACK_UDP_SEND_H

int net_stack_udp_send(uint32_t dst_ip, uint16_t dst_port, uint16_t src_port,
                       const uint8_t *payload, unsigned long len, uint8_t *frame_out,
                       unsigned long *frame_len)
{
    uint8_t dmac[6];
    unsigned long total;
    unsigned long ip_len;
    unsigned ulen;
    unsigned i;
    uint16_t ck;
    uint32_t sip = NET_IP_SELF;
    if (!frame_out || !frame_len)
        return -2;
    if (len > 0 && !payload)
        return -2;
    /* Bounds before any total-length arithmetic: a huge len would wrap
     * `total` back under ETH_FRAME_MAX and overrun frame_out/payload. */
    if (len > (unsigned long)NET_UDP_MAX_PAYLOAD)
        return -2;
    if (dst_ip == 0 || dst_port == 0)
        return -2;
    total = (unsigned long)ETH_HDR_LEN + IP_MIN + (unsigned long)UDP_HDR_LEN + len;
    if (total > (unsigned long)ETH_FRAME_MAX)
        return -2;
    /* Next-hop resolution via the shared subnet-aware rule
     * (net_arp_next_hop, arp_cache_api.h - coordinator integration):
     * on-link destinations resolve to their own MAC and fail closed on
     * a miss so the caller ARPs for the peer itself; off-link ones go
     * to the gateway MAC. The old dst-first-then-gateway fallback sent
     * on-link frames to the gateway MAC, which blackholes them. */
    if (net_arp_next_hop(dst_ip, dmac) != 0)
        return -1;
    for (i = 0; i < ETH_ADDR_LEN; i++)
    {
        frame_out[i] = dmac[i];
        frame_out[6 + i] = NET_MAC_SELF[i];
    }
    frame_out[12] = 0x08;
    frame_out[13] = 0x00;
    ip_len = IP_MIN + (unsigned long)UDP_HDR_LEN + len;
    frame_out[14] = IP_VER_IHL;
    frame_out[15] = IP_TOS_DSCP;
    frame_out[18] = 0x12;
    frame_out[19] = 0x34;
    ip_put_meta(frame_out, (uint16_t)ip_len, IP_PROTO_UDP, IP_TTL_DEFAULT);
    frame_out[24] = 0;
    frame_out[25] = 0;
    stack_ip_put(frame_out, 26, sip);
    stack_ip_put(frame_out, 30, dst_ip);
    ck = net_ip_checksum(frame_out + ETH_HDR_LEN, IP_MIN);
    frame_out[24] = (uint8_t)(ck >> 8);
    frame_out[25] = (uint8_t)(ck & 0xFFu);
    ulen = UDP_HDR_LEN + (unsigned)len;
    /* UDP header: offset 34 = ETH_HDR_LEN(14) + IP_MIN(20) + UDP_OFF_SRC(0) */
    frame_out[34] = (uint8_t)(src_port >> 8);
    frame_out[35] = (uint8_t)(src_port & 0xFFu);
    frame_out[36] = (uint8_t)(dst_port >> 8);
    frame_out[37] = (uint8_t)(dst_port & 0xFFu);
    frame_out[38] = (uint8_t)(ulen >> 8);
    frame_out[39] = (uint8_t)(ulen & 0xFFu);
    frame_out[40] = 0; /* checksum field is folded as zero, then filled in */
    frame_out[41] = 0;
    for (i = 0; i < (unsigned)len; i++)
        frame_out[42 + i] = payload[i]; /* Payload starts at offset 42 */
    ck = net_udp_checksum(sip, dst_ip, frame_out + ETH_HDR_LEN + IP_MIN, ulen);
    if (ck == 0)
        ck = 0xFFFFu; /* RFC 768: on-wire zero means "no checksum" */
    frame_out[40] = (uint8_t)(ck >> 8);
    frame_out[41] = (uint8_t)(ck & 0xFFu);
    *frame_len = total;
    return 0;
}

#endif /* STACK_UDP_SEND_H */
