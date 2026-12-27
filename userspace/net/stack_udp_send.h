/*
 * stack_udp_send.h - UDP frame builder and sender.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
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
    total = (unsigned long)ETH_HDR_LEN + IP_MIN + (unsigned long)UDP_HDR_LEN + len;
    if (total > (unsigned long)ETH_FRAME_MAX)
        return -2;
    /* Next-hop resolution: an on-link destination uses its own ARP entry; an
     * off-link one (DNS server, any routed peer) uses the gateway's MAC.
     * Fail closed only when neither is known - the caller retries after an
     * ARP exchange, it never sends a frame to a guessed address. */
    if (net_arp_lookup(dst_ip, dmac) != 0)
    {
        if (net_arp_lookup(NET_IP_GW, dmac) != 0)
            return -1;
    }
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
