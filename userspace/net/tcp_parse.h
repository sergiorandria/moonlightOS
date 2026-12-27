/*
 * tcp_parse.h - header/segment validators and TCP checksum.
 *
 * Verbatim split from tcp.h; included only by that header. Not
 * standalone: shares protocol constants, parsers and the TCB model
 * defined in earlier unity headers.
 */
#ifndef TCP_PARSE_H
#define TCP_PARSE_H

static inline int tcp_hdr_ok(const uint8_t *f, unsigned long len)
{
    unsigned ihl, off, doff;
    if (!ip_hdr_ok(f, len) || ip_proto(f, len) != IP_PROTO_TCP)
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    if (len < (unsigned long)off + TCP_HDR_MIN)
        return 0;
    doff = (unsigned)(f[off + 12] >> 4) * 4u;
    if (doff < TCP_HDR_MIN)
        return 0;
    if (len < (unsigned long)off + doff)
        return 0;
    return 1;
}

/* TCP segment length from the IP total-length field, not the Ethernet
 * wire length. Short frames are padded to 60 bytes; padding is not part
 * of the segment and must not enter the pseudo-header length, otherwise
 * every padded frame (notably bare ACKs, 14+20+20 = 54 on the wire) fails
 * the checksum at the socket seam while stack.c demux accepts it.
 * Returns 0 when the IP total length cannot cover the TCP header. */
static inline unsigned tcp_seg_len(const uint8_t *f, unsigned long len)
{
    unsigned ihl, off, doff, tot;
    if (!tcp_hdr_ok(f, len))
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    tot = (unsigned)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
    doff = (unsigned)(f[off + 12] >> 4) * 4u;
    if (tot - ihl < doff)
        return 0;
    return tot - ihl;
}

static inline uint16_t tcp_dport(const uint8_t *f, unsigned long len)
{
    unsigned ihl, off;
    if (!tcp_hdr_ok(f, len))
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    return (uint16_t)(((unsigned)f[off + 2] << 8) | (unsigned)f[off + 3]);
}

static inline unsigned tcp_flags(const uint8_t *f, unsigned long len)
{
    unsigned ihl, off;
    if (!tcp_hdr_ok(f, len))
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    return (unsigned)(f[off + 13] & 0x3Fu);
}

/* TCP checksum: same one's complement over the pseudo-header as UDP
 * (cksum.h hardcodes proto 17, so TCP carries its own with proto 6). */
static inline uint16_t net_tcp_checksum(uint32_t src_ip, uint32_t dst_ip, const uint8_t *seg, unsigned slen)
{
    uint32_t sum;
    unsigned i;
    if (!seg)
        return 0;
    sum = ((src_ip >> 16) & 0xFFFFu) + (src_ip & 0xFFFFu) + ((dst_ip >> 16) & 0xFFFFu) + (dst_ip & 0xFFFFu) + 6u +
          (uint32_t)(uint16_t)slen;
    for (i = 0; i + 1 < slen; i += 2)
        sum += (uint32_t)(((uint16_t)seg[i] << 8) | (uint16_t)seg[i + 1]);
    if (i < slen)
        sum += (uint32_t)((uint16_t)seg[i] << 8);
    while (sum >> 16)
        sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)~sum;
}

#endif /* TCP_PARSE_H */
