/*
 * arp_cache_table.h - packet offsets, entry type, table, timeout and pending reply state.
 *
 * Verbatim split from arp_cache.c; included only by arp_cache.c in
 * each including unity build. Not standalone: shares identity,
 * table and reply state defined in earlier unity headers.
 */
#ifndef NET_ARP_CACHE_TABLE_H
#define NET_ARP_CACHE_TABLE_H

/* ARP packet offsets (relative to start of Ethernet frame)
 * Ethernet header is 14 bytes, ARP header starts at offset 14 */
#define ARP_PKT_OFF_HTYPE (ETH_HDR_LEN + ARP_OFF_HTYPE)
#define ARP_PKT_OFF_PTYPE (ETH_HDR_LEN + ARP_OFF_PTYPE)
#define ARP_PKT_OFF_HLEN (ETH_HDR_LEN + ARP_OFF_HLEN)
#define ARP_PKT_OFF_PLEN (ETH_HDR_LEN + ARP_OFF_PLEN)
#define ARP_PKT_OFF_OP (ETH_HDR_LEN + ARP_OFF_OP)
#define ARP_PKT_OFF_SHA (ETH_HDR_LEN + ARP_OFF_SHA)
#define ARP_PKT_OFF_SPA (ETH_HDR_LEN + ARP_OFF_SPA)
#define ARP_PKT_OFF_THA (ETH_HDR_LEN + ARP_OFF_THA)
#define ARP_PKT_OFF_TPA (ETH_HDR_LEN + ARP_OFF_TPA)

struct arp_entry
{
    uint32_t ip;
    uint8_t mac[6];
    uint64_t last;
    int valid;
};

static struct arp_entry s_tab[NET_ARP_MAX];
static uint64_t s_now;
static uint64_t s_timeout_ticks; /* 0 = NET_ARP_TIMEOUT_TICKS (model default) */

void net_arp_set_timeout_ticks(uint64_t ticks) { s_timeout_ticks = ticks; }
static int s_need;
static uint32_t s_rip;
static uint8_t s_rmac[6];

#endif /* NET_ARP_CACHE_TABLE_H */
