/* userspace/net/arp_cache.c - 8-entry ARP table with 60s expiry.
 * Pure C, host-testable, libc-free (byte loops only, no string.h) so the
 * freestanding net ELF can share it. Frame offsets follow arp.h/eth.h.
 * Layout (42B): eth dst[0..5] src[6..11] type[12..13], then ARP payload
 * htype[14..15] ptype[16..17] hlen[18] plen[19] op[20..21] sha[22..27]
 * spa[28..31] tha[32..37] tpa[38..41]. */
#include "arp_cache.h"

#include "arp.h"
#include "eth.h"

const uint8_t NET_MAC_SELF[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
/* QEMU SLIRP virtual gateway (10.0.2.2). Seeding the ARP entry with our
 * own MAC sent every off-link frame to an address the NIC could equate
 * with itself; the gateway has its own OUI-distinct MAC. */
const uint8_t NET_MAC_GW[6] = {0x52, 0x55, 0x0a, 0x00, 0x02, 0x02};
/* Runtime address state (DHCP lease applies here; boot defaults are the
 * hardcoded SLIRP values). Mutable by design: every builder reads the
 * live value, so no call-site changes are needed on lease apply.
 *
 * These are modified only by DHCP (explicit event boundary) and read by
 * packet builders. The network service is single-threaded, so no
 * synchronization is needed: DHCP runs in the same loop as packet
 * processing, and all reads happen between DHCP updates. This invariant
 * must be preserved if the network service ever becomes multi-threaded. */
uint32_t NET_IP_SELF = 0x0A00020Fu;
uint32_t NET_IP_GW = 0x0A000202u;
uint32_t NET_IP_DNS = 0x0A000202u;
uint32_t NET_IP_SUBNET = 0xFFFFFF00u;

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

/* Insert or refresh; table-full evicts the oldest (ties: lowest index). */
static void arp_insert(uint32_t ip, const uint8_t *mac)
{
    unsigned i, vic;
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

int net_arp_build_request(uint32_t target_ip, uint8_t *frame_out)
{
    unsigned i;
    if (!frame_out)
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
    for (i = 0; i < ETH_ADDR_LEN; i++)
    {
        frame_out[ETH_OFF_DST + i] = req[ETH_OFF_SRC + i];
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
