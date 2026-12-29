/*
 * tcp_syn.h - active open SYN builder.
 *
 * Verbatim split from tcp.h; included only by that header. Not
 * standalone: shares protocol constants, parsers and the TCB model
 * defined in earlier unity headers.
 */
#ifndef TCP_SYN_H
#define TCP_SYN_H

/* Active open: init TCB + build SYN with MSS option. */
static inline int net_tcp_syn(struct net_tcp_conn *c, const uint8_t *dmac, uint32_t rip, uint16_t rport, uint16_t lport,
                              uint32_t iss, uint8_t *out, unsigned long *outlen)
{
    unsigned i;
    uint16_t ck;
    unsigned long total;
    if (!c || !dmac || !out || !outlen || rip == 0u || rport == 0u || lport == 0u)
        return -1;
    c->state = NET_TCP_SYN_SENT;
    c->iss = iss;
    c->irs = 0u;
    c->snd_nxt = iss + 1u;
    c->snd_una = iss;
    c->rcv_nxt = 0u;
    c->snd_wnd = (uint16_t)TCP_RX_WINDOW; /* placeholder until the SYN-ACK window */
    c->peer_mss = (uint16_t)TCP_MSS_DEFAULT;
    c->timewait_ticks = 0u; /* fresh connection: no inherited linger override */
    c->seg_sent = 0u;
    c->srtt = 0u;
    c->rttvar = 0u;
    c->rto = 0u;
    c->dupacks = 0u;
    c->lport = lport;
    c->rport = rport;
    c->rip = rip;
    c->retry_deadline = 0u;
    c->retry_count = 0u;
    total = (unsigned long)ETH_HDR_LEN + 20u + (unsigned long)TCP_HDR_MIN + (unsigned long)TCP_SYN_HDR_OPT;
    if (total > 1514UL)
        return -1;
    for (i = 0; i < 6u; i++)
    {
        out[i] = dmac[i];
        out[6 + i] = NET_MAC_SELF[i];
    }
    out[12] = 0x08u;
    out[13] = 0x00u;
    out[14] = 0x45u;
    out[15] = 0x00u;
    out[16] = 0u;
    out[17] = (uint8_t)(20u + TCP_HDR_MIN + TCP_SYN_HDR_OPT);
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
    out[30] = (uint8_t)(rip >> 24);
    out[31] = (uint8_t)(rip >> 16);
    out[32] = (uint8_t)(rip >> 8);
    out[33] = (uint8_t)rip;
    ck = net_ip_checksum(out + ETH_HDR_LEN, IP_MIN);
    out[24] = (uint8_t)(ck >> 8);
    out[25] = (uint8_t)(ck & 0xFFu);
    out[34] = (uint8_t)(lport >> 8);
    out[35] = (uint8_t)lport;
    out[36] = (uint8_t)(rport >> 8);
    out[37] = (uint8_t)rport;
    out[38] = (uint8_t)(iss >> 24);
    out[39] = (uint8_t)(iss >> 16);
    out[40] = (uint8_t)(iss >> 8);
    out[41] = (uint8_t)iss;
    out[42] = 0u;
    out[43] = 0u;
    out[44] = 0u;
    out[45] = 0u;
    out[46] = (uint8_t)(6u << 4);
    out[47] = (uint8_t)TCP_SYN;
    out[48] = (uint8_t)(TCP_RX_WINDOW >> 8);
    out[49] = (uint8_t)(TCP_RX_WINDOW & 0xFFu);
    out[50] = 0u;
    out[51] = 0u;
    out[52] = 0u;
    out[53] = 0u;
    out[54] = (uint8_t)TCP_OPT_MSS;
    out[55] = 4u;
    out[56] = (uint8_t)(TCP_MSS_DEFAULT >> 8);
    out[57] = (uint8_t)TCP_MSS_DEFAULT;
    ck = net_tcp_checksum(NET_IP_SELF, rip, out + ETH_HDR_LEN + IP_MIN, (unsigned)(TCP_HDR_MIN + TCP_SYN_HDR_OPT));
    out[50] = (uint8_t)(ck >> 8);
    out[51] = (uint8_t)(ck & 0xFFu);
    *outlen = total;
    return 0;
}

#endif /* TCP_SYN_H */
