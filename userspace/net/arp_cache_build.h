/*
 * arp_cache_build.h - ARP request and reply frame builders.
 *
 * Verbatim split from arp_cache.c; included only by arp_cache.c in
 * each including unity build. Not standalone: shares identity,
 * table and reply state defined in earlier unity headers.
 */
#ifndef NET_ARP_CACHE_BUILD_H
#define NET_ARP_CACHE_BUILD_H

int net_arp_build_request(uint32_t target_ip, uint8_t *frame_out)
{
    unsigned i;
    if (!frame_out || target_ip == 0u)
        return -1;
    for (i = 0; i < ETH_ADDR_LEN; i++)
    {
        frame_out[ETH_OFF_DST + i] = 0xFF;
        frame_out[ETH_OFF_SRC + i] = NET_MAC_SELF[i];
    }
    frame_out[ETH_OFF_TYPE] = 0x08;
    frame_out[ETH_OFF_TYPE + 1] = 0x06;
    frame_out[ARP_PKT_OFF_HTYPE] = 0x00;
    frame_out[ARP_PKT_OFF_HTYPE + 1] = 0x01;
    frame_out[ARP_PKT_OFF_PTYPE] = 0x08;
    frame_out[ARP_PKT_OFF_PTYPE + 1] = 0x00;
    frame_out[ARP_PKT_OFF_HLEN] = ETH_ADDR_LEN;
    frame_out[ARP_PKT_OFF_PLEN] = 4u;
    frame_out[ARP_PKT_OFF_OP] = 0x00;
    frame_out[ARP_PKT_OFF_OP + 1u] = (uint8_t)ARP_OP_REQUEST;
    arp_mac_copy(frame_out + ARP_PKT_OFF_SHA, NET_MAC_SELF);
    arp_ip_put(frame_out, ARP_PKT_OFF_SPA, NET_IP_SELF);
    for (i = 0; i < ETH_ADDR_LEN; i++)
        frame_out[ARP_PKT_OFF_THA + i] = 0;
    arp_ip_put(frame_out, ARP_PKT_OFF_TPA, target_ip);
    return (int)NET_ARP_FRAME_LEN;
}

int net_arp_build_reply(const uint8_t *req, unsigned long reqlen, uint8_t *frame_out)
{
    uint16_t op;
    unsigned i;
    if (!req || !frame_out)
        return -1;
    if (reqlen < (unsigned long)ETH_HDR_LEN + ARP_HDR_LEN)
        return -1;
    if (!arp_hdr_ok(req, reqlen))
        return -1;
    op = (uint16_t)(((unsigned)req[ARP_PKT_OFF_OP] << 8) | (unsigned)req[ARP_PKT_OFF_OP + 1u]);
    if (op != ARP_OP_REQUEST)
        return -1;
    if (arp_ip_at(req, ARP_PKT_OFF_TPA) != NET_IP_SELF)
        return -1;
    if (arp_ip_at(req, ARP_PKT_OFF_SPA) == NET_IP_SELF)
        return -1; /* sender claims our own address: nothing to answer */
    if (!arp_sender_ok(req, reqlen))
        return -1;
    /* Destination is the ARP sender hardware address (also the target
     * hardware address below), not the Ethernet source field: arp_sender_ok
     * already requires the two to agree, and the reply must address the
     * same machine at both layers. */
    for (i = 0; i < ETH_ADDR_LEN; i++)
    {
        frame_out[ETH_OFF_DST + i] = req[ARP_PKT_OFF_SHA + i];
        frame_out[ETH_OFF_SRC + i] = NET_MAC_SELF[i];
    }
    frame_out[ETH_OFF_TYPE] = 0x08;
    frame_out[ETH_OFF_TYPE + 1] = 0x06;
    frame_out[ARP_PKT_OFF_HTYPE] = 0x00;
    frame_out[ARP_PKT_OFF_HTYPE + 1] = 0x01;
    frame_out[ARP_PKT_OFF_PTYPE] = 0x08;
    frame_out[ARP_PKT_OFF_PTYPE + 1] = 0x00;
    frame_out[ARP_PKT_OFF_HLEN] = ETH_ADDR_LEN;
    frame_out[ARP_PKT_OFF_PLEN] = 4u;
    frame_out[ARP_PKT_OFF_OP] = 0x00;
    frame_out[ARP_PKT_OFF_OP + 1u] = (uint8_t)ARP_OP_REPLY;
    arp_mac_copy(frame_out + ARP_PKT_OFF_SHA, NET_MAC_SELF);
    arp_ip_put(frame_out, ARP_PKT_OFF_SPA, NET_IP_SELF);
    arp_mac_copy(frame_out + ARP_PKT_OFF_THA, req + ARP_PKT_OFF_SHA);
    arp_ip_put(frame_out, ARP_PKT_OFF_TPA, arp_ip_at(req, ARP_PKT_OFF_SPA));
    return (int)NET_ARP_FRAME_LEN;
}

#endif /* NET_ARP_CACHE_BUILD_H */
