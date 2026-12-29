/* userspace/net/arp.h - ARP header view. Parse only, no replies. */
#ifndef NET_ARP_H
#define NET_ARP_H

#include <stdint.h>
#include "eth.h"

#define ARP_HDR_LEN 28u
#define ARP_HTYPE_ETH 1u
#define ARP_PTYPE_IPV4 0x0800u
#define ARP_OP_REQUEST 1u
#define ARP_OP_REPLY 2u

/* ARP header offsets (relative to start of ARP header) */
#define ARP_OFF_HTYPE 0u
#define ARP_OFF_PTYPE 2u
#define ARP_OFF_HLEN 4u
#define ARP_OFF_PLEN 5u
#define ARP_OFF_OP 6u
#define ARP_OFF_SHA 8u
#define ARP_OFF_SPA 14u
#define ARP_OFF_THA 18u
#define ARP_OFF_TPA 24u

static inline int arp_hdr_ok(const uint8_t *f, unsigned long len)
{
    uint16_t ht, pt, op;
    if (!eth_hdr_ok(f, len) || eth_type(f, len) != ETH_TYPE_ARP)
        return 0;
    if (len < (unsigned long)ETH_HDR_LEN + ARP_HDR_LEN)
        return 0;
    ht = (uint16_t)(((unsigned)f[ETH_HDR_LEN] << 8) | (unsigned)f[ETH_HDR_LEN + 1]);
    pt = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
    if (ht != ARP_HTYPE_ETH || pt != ARP_PTYPE_IPV4)
        return 0;
    if (f[ETH_HDR_LEN + 4] != ETH_ADDR_LEN || f[ETH_HDR_LEN + 5] != 4u)
        return 0;
    op = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 6] << 8) | (unsigned)f[ETH_HDR_LEN + 7]);
    if (op != ARP_OP_REQUEST && op != ARP_OP_REPLY)
        return 0;
    return 1;
}

/* Sender-acceptance tier (arp_hdr_ok above stays the format/shape tier,
 * mirroring ip_hdr_ok vs ip_rx_ok): callers that would cache or answer a
 * sender must additionally require a usable unicast sender hardware
 * address identical to the Ethernet source - learning one field while
 * the reply path answers the other would cache a mapping the frame never
 * proved - and a nonzero sender protocol address. A zero sender protocol
 * address is an address probe (RFC 5227), which this stack does not
 * implement: no caller may cache 0.0.0.0 from it. */
static inline int arp_sender_ok(const uint8_t *f, unsigned long len)
{
    unsigned i;
    int sha_zero = 1;
    if (!arp_hdr_ok(f, len))
        return 0;
    if (f[ETH_HDR_LEN + ARP_OFF_SHA] & 0x01u) /* multicast incl. broadcast */
        return 0;
    for (i = 0; i < ETH_ADDR_LEN; i++)
    {
        if (f[ETH_HDR_LEN + ARP_OFF_SHA + i] != 0u)
            sha_zero = 0;
        if (f[ETH_HDR_LEN + ARP_OFF_SHA + i] != f[ETH_OFF_SRC + i])
            return 0;
    }
    if (sha_zero)
        return 0;
    if (f[ETH_HDR_LEN + ARP_OFF_SPA] == 0u && f[ETH_HDR_LEN + ARP_OFF_SPA + 1] == 0u &&
        f[ETH_HDR_LEN + ARP_OFF_SPA + 2] == 0u && f[ETH_HDR_LEN + ARP_OFF_SPA + 3] == 0u)
        return 0;
    return 1;
}

#endif /* NET_ARP_H */
