/*
 * arp_cache_insert.h - address field helpers and oldest-eviction insertion.
 *
 * Verbatim split from arp_cache.c; included only by arp_cache.c in
 * each including unity build. Not standalone: shares identity,
 * table and reply state defined in earlier unity headers.
 */
#ifndef NET_ARP_CACHE_INSERT_H
#define NET_ARP_CACHE_INSERT_H

static uint32_t arp_ip_at(const uint8_t *f, unsigned o)
{
    return (uint32_t)(((uint32_t)f[o] << 24) | ((uint32_t)f[o + 1] << 16) |
                      ((uint32_t)f[o + 2] << 8) | (uint32_t)f[o + 3]);
}

static void arp_ip_put(uint8_t *f, unsigned o, uint32_t ip)
{
    f[o] = (uint8_t)(ip >> 24);
    f[o + 1] = (uint8_t)(ip >> 16);
    f[o + 2] = (uint8_t)(ip >> 8);
    f[o + 3] = (uint8_t)ip;
}

static void arp_mac_copy(uint8_t *d, const uint8_t *s)
{
    unsigned i;
    for (i = 0; i < ETH_ADDR_LEN; i++)
        d[i] = s[i];
}

/* Insert or refresh; table-full evicts the oldest (ties: lowest index).
 * Never caches the zero address, our own address, or a non-unicast MAC:
 * a sender claiming NET_IP_SELF with a foreign MAC must not blackhole
 * loopback resolution, whatever the frame type that carried it. */
static void arp_insert(uint32_t ip, const uint8_t *mac)
{
    unsigned i, vic;
    int mac_zero = 1;
    if (ip == 0u || ip == NET_IP_SELF || !mac)
        return;
    if (mac[0] & 0x01u)
        return;
    for (i = 0; i < ETH_ADDR_LEN; i++)
    {
        if (mac[i] != 0u)
            mac_zero = 0;
    }
    if (mac_zero)
        return;
    for (i = 0; i < NET_ARP_MAX; i++)
    {
        if (s_tab[i].valid && s_tab[i].ip == ip)
        {
            arp_mac_copy(s_tab[i].mac, mac);
            s_tab[i].last = s_now;
            return;
        }
    }
    for (i = 0; i < NET_ARP_MAX; i++)
    {
        if (!s_tab[i].valid)
        {
            s_tab[i].ip = ip;
            arp_mac_copy(s_tab[i].mac, mac);
            s_tab[i].last = s_now;
            s_tab[i].valid = 1;
            return;
        }
    }
    vic = 0;
    for (i = 1; i < NET_ARP_MAX; i++)
    {
        if (s_tab[i].last < s_tab[vic].last)
            vic = i;
    }
    s_tab[vic].ip = ip;
    arp_mac_copy(s_tab[vic].mac, mac);
    s_tab[vic].last = s_now;
    s_tab[vic].valid = 1;
}

#endif /* NET_ARP_CACHE_INSERT_H */
