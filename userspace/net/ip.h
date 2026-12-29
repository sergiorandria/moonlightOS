/* userspace/net/ip.h - IPv4 header checks. Pure C, host-testable.
 * Payload is never interpreted here; ports live in udp.h/tcp.h. */
#ifndef NET_IP_H
#define NET_IP_H

#include <stdint.h>
#include "cksum.h"
#include "eth.h"

#define IP_MIN 20u
#define IP_PROTO_ICMP 1u
#define IP_PROTO_TCP 6u
#define IP_PROTO_UDP 17u

/* IPv4 header offsets (relative to start of IP header) */
#define IP_OFF_VER_IHL 0u
#define IP_OFF_TOS 1u
#define IP_OFF_LEN 2u
#define IP_OFF_ID 4u
#define IP_OFF_FLAGS_FRAG 6u
#define IP_OFF_TTL 8u
#define IP_OFF_PROTO 9u
#define IP_OFF_CKSUM 10u
#define IP_OFF_SRC 12u
#define IP_OFF_DST 16u

/* IPv4 constants */
#define IP_VER_IHL 0x45u /* Version 4, IHL 5 (20 bytes) */
#define IP_TOS_DSCP 0x00u
#define IP_TTL_DEFAULT 64u

static inline unsigned ip_ihl_bytes(const uint8_t *f, unsigned long len)
{
    unsigned ihl;
    if (!f || len < (unsigned long)(ETH_HDR_LEN + IP_MIN))
        return 0;
    if ((f[ETH_HDR_LEN] >> 4) != 4u)
        return 0;
    ihl = (unsigned)(f[ETH_HDR_LEN] & 0x0Fu) * 4u;
    if (ihl < IP_MIN)
        return 0;
    if (len < (unsigned long)ETH_HDR_LEN + ihl)
        return 0;
    return ihl;
}

static inline unsigned ip_proto(const uint8_t *f, unsigned long len)
{
    if (!ip_ihl_bytes(f, len))
        return 0;
    return f[ETH_HDR_LEN + 9];
}

/* Shape/length tier: version and IHL (ip_ihl_bytes), total length covering
 * the header and fitting the buffer, and total length within the 1500-byte
 * IP MTU implied by ETH_FRAME_MAX. Bytes past ETH_HDR_LEN+tot are Ethernet
 * padding: downstream code must take every length from tot, never from len.
 * Field-value acceptance (checksum, TTL, fragmentation) is ip_rx_ok below;
 * *_hdr_ok stay shape checks so their callers keep one meaning per name. */
static inline int ip_hdr_ok(const uint8_t *f, unsigned long len)
{
    unsigned ihl = ip_ihl_bytes(f, len);
    uint16_t tot;
    if (!ihl)
        return 0;
    tot = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
    if (tot < ihl)
        return 0;
    if ((unsigned long)tot > (unsigned long)(ETH_FRAME_MAX - ETH_HDR_LEN))
        return 0;
    if ((unsigned long)ETH_HDR_LEN + tot > len)
        return 0;
    return 1;
}

/* Wire-acceptance tier, applied once at the RX boundary (stack_rx.h and the
 * ICMP reply builder) because reassembly and option processing do not
 * exist here:
 *  - header checksum must fold to zero (RFC 791 section 3.1; a bad checksum
 *    datagram is discarded, RFC 1122 section 3.2.2);
 *  - TTL 0 refused: no forwarder may pass it and no endpoint protocol may
 *    consume it as a live datagram (RFC 791 TTL field);
 *  - any fragment refused (MF set or nonzero offset) and reserved flag bit
 *    set refused: without reassembly a fragment payload is not a transport
 *    header, so parsing it as one would queue attacker-chosen bytes
 *    (RFC 791 fragmentation). DF with offset 0 is the accepted shape;
 *  - 0.0.0.0 source or destination refused: not a usable unicast endpoint
 *    on the wire (RFC 1122 section 3.2.1.3 class of invalid addresses);
 *  - options (IHL > 20) are IGNORED, not refused: the header is skipped by
 *    IHL and no option semantics are processed. This is an explicit
 *    ignore rule, kept because every builder here emits IHL 20 and peers
 *    may send benign options.
 * Length coherence (tot vs ihl vs buffer vs MTU) is inherited from
 * ip_hdr_ok; trailing padding past tot stays padding. */
static inline int ip_rx_ok(const uint8_t *f, unsigned long len)
{
    unsigned ihl = ip_ihl_bytes(f, len);
    unsigned ff;
    unsigned i;
    if (!ip_hdr_ok(f, len))
        return 0;
    if (f[ETH_HDR_LEN + IP_OFF_TTL] == 0u)
        return 0;
    ff = ((unsigned)f[ETH_HDR_LEN + IP_OFF_FLAGS_FRAG] << 8) |
         (unsigned)f[ETH_HDR_LEN + IP_OFF_FLAGS_FRAG + 1];
    if (ff & 0x8000u) /* reserved: RFC 791 says must be zero */
        return 0;
    if (ff & 0x2000u) /* MF: more fragments follow */
        return 0;
    if (ff & 0x1FFFu) /* fragment offset: not the first fragment */
        return 0;
    if (net_ip_checksum(f + ETH_HDR_LEN, ihl) != 0)
        return 0;
    for (i = 0; i < 4u; i++) /* bound: 4 */
    {
        if (f[ETH_HDR_LEN + IP_OFF_SRC + i] != 0u)
            break;
    }
    if (i == 4u)
        return 0;
    for (i = 0; i < 4u; i++) /* bound: 4 */
    {
        if (f[ETH_HDR_LEN + IP_OFF_DST + i] != 0u)
            break;
    }
    if (i == 4u)
        return 0;
    return 1;
}

/* Emit the IPv4 fields that are easy to shift by one: total length
 * (16-17), the flags/fragment halfword (20-21; 0x4000 = DF, no fragment)
 * and the TTL/protocol pair (22/23). Writing the TTL into the flags byte
 * was a latent field corruption (R3.7/N6). */
static inline void ip_put_meta(uint8_t *out, uint16_t total_len, uint8_t proto, uint8_t ttl)
{
    out[16] = (uint8_t)(total_len >> 8);
    out[17] = (uint8_t)(total_len & 0xFFu);
    out[20] = 0x40u; /* DF, no fragment */
    out[21] = 0x00u;
    out[22] = ttl;
    out[23] = proto;
}

#endif /* NET_IP_H */
