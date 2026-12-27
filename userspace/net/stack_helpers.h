/*
 * stack_helpers.h - IP byte helpers and TCP ACK parking/building.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_HELPERS_H
#define STACK_HELPERS_H

static uint32_t stack_ip_at(const uint8_t *f, unsigned o)
{
    return (uint32_t)(((uint32_t)f[o] << 24) | ((uint32_t)f[o + 1] << 16) |
                      ((uint32_t)f[o + 2] << 8) | (uint32_t)f[o + 3]);
}

static void stack_ip_put(uint8_t *f, unsigned o, uint32_t ip)
{
    f[o] = (uint8_t)(ip >> 24);
    f[o + 1] = (uint8_t)(ip >> 16);
    f[o + 2] = (uint8_t)(ip >> 8);
    f[o + 3] = (uint8_t)ip;
}

/* Byte-loop slot copy: same libc-free discipline as udp_slot_copy. */
static void tcp_slot_copy(struct tcp_slot *d, const struct tcp_slot *s)
{
    unsigned i;
    d->src_ip = s->src_ip;
    d->src_port = s->src_port;
    d->dst_port = s->dst_port;
    d->len = s->len;
    for (i = 0; i < (unsigned)sizeof(d->payload); i++) /* bound: 536 */
        d->payload[i] = s->payload[i];
}

/* Park one pure ACK (seq = snd_nxt, ack = rcv_nxt) for the bound TCB.
 * Byte-mirrors the tcp.h pure-ACK reply (same IP id/TTL/window). */
static void tcp_ack_park_dport(uint16_t dport, const uint8_t *frame, unsigned long flen)
{
    unsigned i, k;
    for (i = 0; i < NET_TCP_ACK_SLOTS; i++) /* bound: 4 */
    {
        if (s_tack[i].used && s_tack[i].dport == dport)
            break;
    }
    if (i >= NET_TCP_ACK_SLOTS)
    {
        for (k = 0; k < NET_TCP_ACK_SLOTS; k++) /* bound: 4 */
        {
            if (!s_tack[k].used)
                break;
        }
        i = (k < NET_TCP_ACK_SLOTS) ? k : 0u; /* full: overwrite oldest */
    }
    s_tack[i].dport = dport;
    s_tack[i].len = flen;
    for (k = 0; k < (unsigned)sizeof(s_tack[i].frame); k++) /* bound: 54 */
        s_tack[i].frame[k] = frame[k];
    s_tack[i].used = 1;
}

static void tcp_ack_build(const struct net_tcp_conn *c, const uint8_t *f, uint16_t dport)
{
    unsigned i;
    uint16_t ck;
    uint8_t fr[ETH_HDR_LEN + IP_MIN + TCP_HDR_MIN];
    uint32_t sip = stack_ip_at(f, ETH_HDR_LEN + 12);
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        fr[i] = f[6 + i];
        fr[6 + i] = NET_MAC_SELF[i];
    }
    fr[12] = 0x08u;
    fr[13] = 0x00u;
    fr[14] = 0x45u;
    fr[15] = 0x00u;
    fr[16] = 0u;
    fr[17] = 40u;
    fr[18] = 0x12u;
    fr[19] = 0x34u;
    fr[20] = 0x40u;
    fr[21] = 0x00u;
    fr[22] = 64u;
    fr[23] = IP_PROTO_TCP;
    fr[24] = 0u;
    fr[25] = 0u;
    stack_ip_put(fr, 26, (uint32_t)NET_IP_SELF);
    stack_ip_put(fr, 30, sip);
    ck = net_ip_checksum(fr + ETH_HDR_LEN, IP_MIN);
    fr[24] = (uint8_t)(ck >> 8);
    fr[25] = (uint8_t)(ck & 0xFFu);
    fr[34] = (uint8_t)(c->lport >> 8);
    fr[35] = (uint8_t)c->lport;
    fr[36] = (uint8_t)(c->rport >> 8);
    fr[37] = (uint8_t)c->rport;
    fr[38] = (uint8_t)(c->snd_nxt >> 24);
    fr[39] = (uint8_t)(c->snd_nxt >> 16);
    fr[40] = (uint8_t)(c->snd_nxt >> 8);
    fr[41] = (uint8_t)c->snd_nxt;
    fr[42] = (uint8_t)(c->rcv_nxt >> 24);
    fr[43] = (uint8_t)(c->rcv_nxt >> 16);
    fr[44] = (uint8_t)(c->rcv_nxt >> 8);
    fr[45] = (uint8_t)c->rcv_nxt;
    fr[46] = (uint8_t)(5u << 4);
    fr[47] = (uint8_t)TCP_ACK;
    fr[48] = (uint8_t)(TCP_RX_WINDOW >> 8);
    fr[49] = (uint8_t)(TCP_RX_WINDOW & 0xFFu);
    fr[50] = 0u;
    fr[51] = 0u;
    fr[52] = 0u;
    fr[53] = 0u;
    ck = net_tcp_checksum((uint32_t)NET_IP_SELF, sip, fr + ETH_HDR_LEN + IP_MIN,
                          (unsigned)TCP_HDR_MIN);
    fr[50] = (uint8_t)(ck >> 8);
    fr[51] = (uint8_t)(ck & 0xFFu);
    tcp_ack_park_dport(dport, fr, sizeof(fr));
}

#endif /* STACK_HELPERS_H */
