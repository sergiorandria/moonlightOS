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
