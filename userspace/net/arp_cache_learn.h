/*
 * arp_cache_learn.h - frame learning and pending-reply access.
 *
 * Verbatim split from arp_cache.c; included only by arp_cache.c in
 * each including unity build. Not standalone: shares identity,
 * table and reply state defined in earlier unity headers.
 */
#ifndef NET_ARP_CACHE_LEARN_H
#define NET_ARP_CACHE_LEARN_H

void net_arp_learn(const uint8_t *frame, unsigned long len)
{
    uint16_t op;
    uint32_t spa, tpa;
    if (!frame || len < (unsigned long)ETH_HDR_LEN + ARP_HDR_LEN)
        return;
    if (!arp_hdr_ok(frame, len))
        return;
    op = (uint16_t)(((unsigned)frame[ARP_PKT_OFF_OP] << 8) | (unsigned)frame[ARP_PKT_OFF_OP + 1u]);
    spa = arp_ip_at(frame, ARP_PKT_OFF_SPA);
    tpa = arp_ip_at(frame, ARP_PKT_OFF_TPA);
    if (op == ARP_OP_REPLY)
    {
        arp_insert(spa, frame + ARP_PKT_OFF_SHA);
        return;
    }
    if (op == ARP_OP_REQUEST && tpa == NET_IP_SELF)
    {
        arp_insert(spa, frame + ARP_PKT_OFF_SHA);
        s_rip = spa;
        arp_mac_copy(s_rmac, frame + ARP_PKT_OFF_SHA);
        s_need = 1;
    }
}

int net_arp_need_reply(uint32_t *sender_ip, uint8_t *sender_mac)
{
    if (!s_need)
        return 0;
    if (sender_ip)
        *sender_ip = s_rip;
    if (sender_mac)
        arp_mac_copy(sender_mac, s_rmac);
    s_need = 0;
    return 1;
}

#endif /* NET_ARP_CACHE_LEARN_H */
