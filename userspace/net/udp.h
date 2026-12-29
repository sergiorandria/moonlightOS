/* userspace/net/udp.h - UDP header view + validation. Datagram queues and
 * sockets live in sock.c / the net ELF; this header is the pure parser.
 *
 * Contract: udp_hdr_ok accepts only a complete, unfragmented UDP/IPv4
 * datagram inside its IP total length. UDP length is bounded by the IP
 * payload (tot - ihl), never by the padded Ethernet frame length; a
 * destination port of 0 (reserved) is rejected; MF-set or nonzero-offset
 * fragments are rejected because this stack does no reassembly (a
 * fragment must never be delivered as a standalone datagram). Source
 * port 0 is accepted (RFC 768: sender expects no reply). */
#ifndef NET_UDP_H
#define NET_UDP_H

#include <stdint.h>
#include "ip.h"

#define UDP_HDR_LEN 8u

/* UDP header offsets (relative to start of UDP header) */
#define UDP_OFF_SRC 0u
#define UDP_OFF_DST 2u
#define UDP_OFF_LEN 4u
#define UDP_OFF_CKSUM 6u

static inline int udp_hdr_ok(const uint8_t *f, unsigned long len)
{
    unsigned ihl, off;
    uint16_t ulen, tot, frag, dport;
    if (!ip_hdr_ok(f, len) || ip_proto(f, len) != IP_PROTO_UDP)
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    if (len < (unsigned long)off + UDP_HDR_LEN)
        return 0;
    /* ip_hdr_ok guarantees ihl <= tot and ETH_HDR_LEN + tot <= len, so
     * every byte read below is in bounds. */
    tot = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
    frag = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 6] << 8) | (unsigned)f[ETH_HDR_LEN + 7]);
    if ((frag & 0x2000u) || (frag & 0x1FFFu))
        return 0; /* MF set or fragment offset nonzero: no reassembly here */
    ulen = (uint16_t)(((unsigned)f[off + 4] << 8) | (unsigned)f[off + 5]);
    if (ulen < UDP_HDR_LEN)
        return 0;
    if ((unsigned)ihl + (unsigned)ulen > (unsigned)tot)
        return 0; /* ulen must fit the IP payload, not frame padding */
    if ((unsigned long)off + ulen > len)
        return 0;
    dport = (uint16_t)(((unsigned)f[off + 2] << 8) | (unsigned)f[off + 3]);
    if (dport == 0)
        return 0; /* port 0 is reserved, never a valid destination */
    return 1;
}

static inline uint16_t udp_dport(const uint8_t *f, unsigned long len)
{
    unsigned ihl, off;
    if (!udp_hdr_ok(f, len))
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    return (uint16_t)(((unsigned)f[off + 2] << 8) | (unsigned)f[off + 3]);
}

#endif /* NET_UDP_H */
