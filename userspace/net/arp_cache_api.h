/*
 * arp_cache_api.h - table initialization, lookup and invalidation.
 *
 * Verbatim split from arp_cache.c; included only by arp_cache.c in
 * each including unity build. Not standalone: shares identity,
 * table and reply state defined in earlier unity headers.
 */
#ifndef NET_ARP_CACHE_API_H
#define NET_ARP_CACHE_API_H

void net_arp_init(void)
{
    unsigned i;
    for (i = 0; i < NET_ARP_MAX; i++)
        s_tab[i].valid = 0;
    s_now = 0;
    s_need = 0;
    s_rip = 0;
    for (i = 0; i < ETH_ADDR_LEN; i++)
        s_rmac[i] = 0;
    /* Seed gateway (design Sec 3: QEMU SLIRP 10.0.2.2). */
    s_tab[0].ip = NET_IP_GW;
    arp_mac_copy(s_tab[0].mac, NET_MAC_GW);
    s_tab[0].last = 0;
    s_tab[0].valid = 1;
}

int net_arp_lookup(uint32_t ip, uint8_t *mac_out)
{
    unsigned i;
    if (!mac_out)
        return -1;
    for (i = 0; i < NET_ARP_MAX; i++)
    {
        if (s_tab[i].valid && s_tab[i].ip == ip)
        {
            arp_mac_copy(mac_out, s_tab[i].mac);
            return 0;
        }
    }
    return -1;
}

/* Subnet-aware next-hop resolution: an on-link destination (same subnet
 * as NET_IP_SELF under NET_IP_SUBNET) resolves to its own MAC and fails
 * closed on a cache miss so the caller ARPs for the peer itself; an
 * off-link destination resolves through NET_IP_GW. Sending an on-link
 * frame to the gateway MAC, or an off-link frame to a cached peer MAC,
 * both blackhole on a real segment - the caller-side copies of this
 * logic diverged before (v2_main_diag.h resolved the hop correctly,
 * stack_udp_send.h looked the destination up first). Shared here so
 * callers converge on one rule; wiring stack_udp_send.h and the TCP
 * builders onto it is a shared-interface change for their owners. */
int net_arp_next_hop(uint32_t dst_ip, uint8_t *mac_out)
{
    uint32_t hop;
    if (!mac_out || dst_ip == 0u)
        return -1;
    hop = (((dst_ip ^ NET_IP_SELF) & NET_IP_SUBNET) != 0u) ? NET_IP_GW : dst_ip;
    return net_arp_lookup(hop, mac_out);
}

void net_arp_invalidate(uint32_t ip)
{
    unsigned i;
    for (i = 0; i < NET_ARP_MAX; i++)
    {
        if (s_tab[i].valid && s_tab[i].ip == ip)
            s_tab[i].valid = 0;
    }
}

#endif /* NET_ARP_CACHE_API_H */
