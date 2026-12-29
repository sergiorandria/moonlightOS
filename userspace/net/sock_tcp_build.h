/*
 * sock_tcp_build.h - data, FIN and RST segment builders.
 *
 * Verbatim split from sock.c; included only by sock.c (and host tests
 * that include sock.c directly). Not standalone: shares socket/TCB
 * tables and helpers defined in earlier unity headers.
 */
#ifndef SOCK_TCP_BUILD_H
#define SOCK_TCP_BUILD_H

/* In-order TCP data segment (one slice, PSH|ACK): seq = snd_nxt, ack =
 * rcv_nxt, payload capped at TCP_MSS_DEFAULT 536 (total frame
 * 14+20+20+len <= 590 <= 1514, same wire bound as the SYN path). The
 * destination MAC resolves via ARP; a miss fails closed with no frame and
 * no sequence advance. Advances snd_nxt by len on success. */
static int tcp_data_build(struct net_tcp_conn *c, const uint8_t *buf, unsigned long len, uint8_t *out,
                          unsigned long *outlen)
{
    uint8_t dmac[6];
    unsigned long total;
    unsigned long ip_len;
    unsigned i;
    uint16_t ck;
    if (!c || (len > 0 && !buf) || !out || !outlen)
        return -1;
    if (len > (unsigned long)TCP_MSS_DEFAULT)
        return -1;
    if (len > (unsigned long)tcp_eff_mss(c))
        return -1; /* peer MSS learned at the SYN-ACK leg (0 = refuse) */
    total = (unsigned long)14 + 20u + (unsigned long)TCP_HDR_MIN + len;
    if (total > 1514UL)
        return -1;
    /* Next hop: the peer's own ARP entry when it has one, else the gateway -
     * off-link peers are routed, not refused (same rule as the UDP builder).
     * Fail closed only when neither is known. */
    if (net_arp_lookup(c->rip, dmac) != 0 && net_arp_lookup(NET_IP_GW, dmac) != 0)
        return -1;
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        out[i] = dmac[i];
        out[6 + i] = NET_MAC_SELF[i];
    }
    out[12] = 0x08u;
    out[13] = 0x00u;
    ip_len = 20u + (unsigned long)TCP_HDR_MIN + len;
    out[14] = 0x45u;
    out[15] = 0x00u;
    out[16] = (uint8_t)(ip_len >> 8);
    out[17] = (uint8_t)(ip_len & 0xFFu);
    out[18] = 0x12u;
    out[19] = 0x34u;
    out[20] = 0x40u;
    out[21] = 0x00u;
    out[22] = 64u;
    out[23] = IP_PROTO_TCP;
    out[24] = 0u;
    out[25] = 0u;
    out[26] = (uint8_t)(NET_IP_SELF >> 24);
    out[27] = (uint8_t)(NET_IP_SELF >> 16);
    out[28] = (uint8_t)(NET_IP_SELF >> 8);
    out[29] = (uint8_t)NET_IP_SELF;
    out[30] = (uint8_t)(c->rip >> 24);
    out[31] = (uint8_t)(c->rip >> 16);
    out[32] = (uint8_t)(c->rip >> 8);
    out[33] = (uint8_t)c->rip;
    ck = net_ip_checksum(out + 14, 20);
    out[24] = (uint8_t)(ck >> 8);
    out[25] = (uint8_t)(ck & 0xFFu);
    out[34] = (uint8_t)(c->lport >> 8);
    out[35] = (uint8_t)c->lport;
    out[36] = (uint8_t)(c->rport >> 8);
    out[37] = (uint8_t)c->rport;
    out[38] = (uint8_t)(c->snd_nxt >> 24);
    out[39] = (uint8_t)(c->snd_nxt >> 16);
    out[40] = (uint8_t)(c->snd_nxt >> 8);
    out[41] = (uint8_t)c->snd_nxt;
    out[42] = (uint8_t)(c->rcv_nxt >> 24);
    out[43] = (uint8_t)(c->rcv_nxt >> 16);
    out[44] = (uint8_t)(c->rcv_nxt >> 8);
    out[45] = (uint8_t)c->rcv_nxt;
    out[46] = (uint8_t)(5u << 4);
    out[47] = (uint8_t)(TCP_PSH | TCP_ACK);
    out[48] = (uint8_t)(TCP_RX_WINDOW >> 8);
    out[49] = (uint8_t)(TCP_RX_WINDOW & 0xFFu); /* same window as the SYN path */
    out[50] = 0u;
    out[51] = 0u;
    for (i = 0; i < (unsigned)len; i++) /* bound: 536 */
        out[54 + i] = buf[i];
    ck = net_tcp_checksum((uint32_t)NET_IP_SELF, c->rip, out + 34, (unsigned)((unsigned long)TCP_HDR_MIN + len));
    out[50] = (uint8_t)(ck >> 8);
    out[51] = (uint8_t)(ck & 0xFFu);
    *outlen = total;
    c->snd_nxt += (uint32_t)len;
    return 0;
}

/* Header-only FIN|ACK (active close, RFC 793 section 3.5: seq = snd_nxt, ack =
 * rcv_nxt, no payload; total 14+20+20 = 54 <= 1514, same wire bound as
 * the data path). The destination MAC resolves via ARP; a miss fails
 * closed with no frame and no sequence advance. Advances snd_nxt by 1:
 * FIN consumes one sequence number, so the covering peer ACK (next
 * slice) is the post-FIN snd_nxt. */
static int tcp_fin_build(struct net_tcp_conn *c, uint8_t *out, unsigned long *outlen)
{
    uint8_t dmac[6];
    unsigned long total;
    unsigned long ip_len;
    unsigned i;
    uint16_t ck;
    if (!c || !out || !outlen)
        return -1;
    total = (unsigned long)14 + 20u + (unsigned long)TCP_HDR_MIN;
    if (total > 1514UL)
        return -1;
    /* Next hop: the peer's own ARP entry when it has one, else the gateway -
     * off-link peers are routed, not refused (same rule as the UDP builder).
     * Fail closed only when neither is known. */
    if (net_arp_lookup(c->rip, dmac) != 0 && net_arp_lookup(NET_IP_GW, dmac) != 0)
        return -1;
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        out[i] = dmac[i];
        out[6 + i] = NET_MAC_SELF[i];
    }
    out[12] = 0x08u;
    out[13] = 0x00u;
    ip_len = 20u + (unsigned long)TCP_HDR_MIN;
    out[14] = 0x45u;
    out[15] = 0x00u;
    out[16] = (uint8_t)(ip_len >> 8);
    out[17] = (uint8_t)(ip_len & 0xFFu);
    out[18] = 0x12u;
    out[19] = 0x34u;
    out[20] = 0x40u;
    out[21] = 0x00u;
    out[22] = 64u;
    out[23] = IP_PROTO_TCP;
    out[24] = 0u;
    out[25] = 0u;
    out[26] = (uint8_t)(NET_IP_SELF >> 24);
    out[27] = (uint8_t)(NET_IP_SELF >> 16);
    out[28] = (uint8_t)(NET_IP_SELF >> 8);
    out[29] = (uint8_t)NET_IP_SELF;
    out[30] = (uint8_t)(c->rip >> 24);
    out[31] = (uint8_t)(c->rip >> 16);
    out[32] = (uint8_t)(c->rip >> 8);
    out[33] = (uint8_t)c->rip;
    ck = net_ip_checksum(out + 14, 20);
    out[24] = (uint8_t)(ck >> 8);
    out[25] = (uint8_t)(ck & 0xFFu);
    out[34] = (uint8_t)(c->lport >> 8);
    out[35] = (uint8_t)c->lport;
    out[36] = (uint8_t)(c->rport >> 8);
    out[37] = (uint8_t)c->rport;
    out[38] = (uint8_t)(c->snd_nxt >> 24);
    out[39] = (uint8_t)(c->snd_nxt >> 16);
    out[40] = (uint8_t)(c->snd_nxt >> 8);
    out[41] = (uint8_t)c->snd_nxt;
    out[42] = (uint8_t)(c->rcv_nxt >> 24);
    out[43] = (uint8_t)(c->rcv_nxt >> 16);
    out[44] = (uint8_t)(c->rcv_nxt >> 8);
    out[45] = (uint8_t)c->rcv_nxt;
    out[46] = (uint8_t)(5u << 4);
    out[47] = (uint8_t)(TCP_FIN | TCP_ACK);
    out[48] = (uint8_t)(TCP_RX_WINDOW >> 8);
    out[49] = (uint8_t)(TCP_RX_WINDOW & 0xFFu); /* same window as SYN/data */
    out[50] = 0u;
    out[51] = 0u;
    out[52] = 0u;
    out[53] = 0u;
    ck = net_tcp_checksum((uint32_t)NET_IP_SELF, c->rip, out + 34, (unsigned)TCP_HDR_MIN);
    out[50] = (uint8_t)(ck >> 8);
    out[51] = (uint8_t)(ck & 0xFFu);
    *outlen = total;
    c->snd_nxt += 1u;
    return 0;
}

/* Header-only RST|ACK (retry-exhaustion abort, RFC 793 section 3.5: seq =
 * snd_nxt, ack = rcv_nxt, no payload; total 14+20+20 = 54 <= 1514, same
 * wire bound as the FIN path). The destination MAC resolves via ARP; a
 * miss fails closed with no frame. Unlike FIN, RST consumes no sequence
 * number, so snd_nxt is untouched (a later FIN-ACK match in Task 3 still
 * sees the pre-RST edge). */
static int tcp_rst_build(struct net_tcp_conn *c, uint8_t *out, unsigned long *outlen)
{
    uint8_t dmac[6];
    unsigned long total;
    unsigned long ip_len;
    unsigned i;
    uint16_t ck;
    if (!c || !out || !outlen)
        return -1;
    total = (unsigned long)14 + 20u + (unsigned long)TCP_HDR_MIN;
    if (total > 1514UL)
        return -1;
    /* Next hop: the peer's own ARP entry when it has one, else the gateway -
     * off-link peers are routed, not refused (same rule as the UDP builder).
     * Fail closed only when neither is known. */
    if (net_arp_lookup(c->rip, dmac) != 0 && net_arp_lookup(NET_IP_GW, dmac) != 0)
        return -1;
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        out[i] = dmac[i];
        out[6 + i] = NET_MAC_SELF[i];
    }
    out[12] = 0x08u;
    out[13] = 0x00u;
    ip_len = 20u + (unsigned long)TCP_HDR_MIN;
    out[14] = 0x45u;
    out[15] = 0x00u;
    out[16] = (uint8_t)(ip_len >> 8);
    out[17] = (uint8_t)(ip_len & 0xFFu);
    out[18] = 0x12u;
    out[19] = 0x34u;
    out[20] = 0x40u;
    out[21] = 0x00u;
    out[22] = 64u;
    out[23] = IP_PROTO_TCP;
    out[24] = 0u;
    out[25] = 0u;
    out[26] = (uint8_t)(NET_IP_SELF >> 24);
    out[27] = (uint8_t)(NET_IP_SELF >> 16);
    out[28] = (uint8_t)(NET_IP_SELF >> 8);
    out[29] = (uint8_t)NET_IP_SELF;
    out[30] = (uint8_t)(c->rip >> 24);
    out[31] = (uint8_t)(c->rip >> 16);
    out[32] = (uint8_t)(c->rip >> 8);
    out[33] = (uint8_t)c->rip;
    ck = net_ip_checksum(out + 14, 20);
    out[24] = (uint8_t)(ck >> 8);
    out[25] = (uint8_t)(ck & 0xFFu);
    out[34] = (uint8_t)(c->lport >> 8);
    out[35] = (uint8_t)c->lport;
    out[36] = (uint8_t)(c->rport >> 8);
    out[37] = (uint8_t)c->rport;
    out[38] = (uint8_t)(c->snd_nxt >> 24);
    out[39] = (uint8_t)(c->snd_nxt >> 16);
    out[40] = (uint8_t)(c->snd_nxt >> 8);
    out[41] = (uint8_t)c->snd_nxt;
    out[42] = (uint8_t)(c->rcv_nxt >> 24);
    out[43] = (uint8_t)(c->rcv_nxt >> 16);
    out[44] = (uint8_t)(c->rcv_nxt >> 8);
    out[45] = (uint8_t)c->rcv_nxt;
    out[46] = (uint8_t)(5u << 4);
    out[47] = (uint8_t)(TCP_RST | TCP_ACK);
    out[48] = (uint8_t)(TCP_RX_WINDOW >> 8);
    out[49] = (uint8_t)(TCP_RX_WINDOW & 0xFFu); /* same window as SYN/data */
    out[50] = 0u;
    out[51] = 0u;
    out[52] = 0u;
    out[53] = 0u;
    ck = net_tcp_checksum((uint32_t)NET_IP_SELF, c->rip, out + 34, (unsigned)TCP_HDR_MIN);
    out[50] = (uint8_t)(ck >> 8);
    out[51] = (uint8_t)(ck & 0xFFu);
    *outlen = total;
    return 0;
}

#endif /* SOCK_TCP_BUILD_H */
