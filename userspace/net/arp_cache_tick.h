/*
 * arp_cache_tick.h - entry expiry tick.
 *
 * Verbatim split from arp_cache.c; included only by arp_cache.c in
 * each including unity build. Not standalone: shares identity,
 * table and reply state defined in earlier unity headers.
 */
#ifndef NET_ARP_CACHE_TICK_H
#define NET_ARP_CACHE_TICK_H

void net_arp_tick(uint64_t now_ticks)
{
    unsigned i;
    s_now = now_ticks;
    for (i = 0; i < NET_ARP_MAX; i++)
    {
        if (s_tab[i].valid && now_ticks >= s_tab[i].last &&
            now_ticks - s_tab[i].last >
                (s_timeout_ticks ? s_timeout_ticks : NET_ARP_TIMEOUT_TICKS))
            s_tab[i].valid = 0;
    }
}

#endif /* NET_ARP_CACHE_TICK_H */
