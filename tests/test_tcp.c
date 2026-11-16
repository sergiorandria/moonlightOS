/* tests/test_tcp.c - TCP socket-API seam vectors (real API: table +
 * handshake bind + send seam + RX demux). Single-TU pattern: sock.c and
 * stack.c are included so the bind accessors (declared only in sock.c,
 * not sock.h) and the RX queue live in one translation unit. */
#include "../userspace/net/sock.c"
#include "../userspace/net/stack.c"
#include "../userspace/net/stack.h"
#include <stdio.h>
#include <string.h>

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

/* Build an RX TCP frame (eth + IP/20 + TCP/20 + payload) with valid
 * checksums. Returns the total frame length. */
static unsigned t_mk_tcp(uint8_t *f, const uint8_t *smac, uint32_t sip, uint16_t sport, uint16_t dport, uint32_t seq,
                         uint32_t ack, uint8_t flags, const uint8_t *pay, unsigned paylen)
{
    unsigned tot, i;
    uint16_t ck;
    tot = 20u + 20u + paylen;
    for (i = 0; i < 6; i++) /* bound: 6 */
    {
        f[i] = NET_MAC_SELF[i];
        f[6 + i] = smac[i];
    }
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[14] = 0x45u;
    f[15] = 0x00u;
    f[16] = (uint8_t)(tot >> 8);
    f[17] = (uint8_t)(tot & 0xFFu);
    f[18] = 0x12u;
    f[19] = 0x34u;
    f[20] = 0x40u;
    f[21] = 0x00u;
    f[22] = 64u;
    f[23] = IP_PROTO_TCP;
    f[24] = 0u;
    f[25] = 0u;
    f[26] = (uint8_t)(sip >> 24);
    f[27] = (uint8_t)(sip >> 16);
    f[28] = (uint8_t)(sip >> 8);
    f[29] = (uint8_t)sip;
    f[30] = (uint8_t)(NET_IP_SELF >> 24);
    f[31] = (uint8_t)(NET_IP_SELF >> 16);
    f[32] = (uint8_t)(NET_IP_SELF >> 8);
    f[33] = (uint8_t)NET_IP_SELF;
    ck = net_ip_checksum(f + 14, 20);
    f[24] = (uint8_t)(ck >> 8);
    f[25] = (uint8_t)(ck & 0xFFu);
    f[34] = (uint8_t)(sport >> 8);
    f[35] = (uint8_t)sport;
    f[36] = (uint8_t)(dport >> 8);
    f[37] = (uint8_t)dport;
    f[38] = (uint8_t)(seq >> 24);
    f[39] = (uint8_t)(seq >> 16);
    f[40] = (uint8_t)(seq >> 8);
    f[41] = (uint8_t)seq;
    f[42] = (uint8_t)(ack >> 24);
    f[43] = (uint8_t)(ack >> 16);
    f[44] = (uint8_t)(ack >> 8);
    f[45] = (uint8_t)ack;
    f[46] = (uint8_t)(5u << 4);
    f[47] = flags;
    f[48] = 0x08u;
    f[49] = 0x00u;
    f[50] = 0u;
    f[51] = 0u;
    for (i = 0; i < paylen; i++) /* bound: 537 */
        f[54 + i] = pay[i];
    ck = net_tcp_checksum(sip, (uint32_t)NET_IP_SELF, f + 34, 20u + paylen);
    f[50] = (uint8_t)(ck >> 8);
    f[51] = (uint8_t)(ck & 0xFFu);
    return 14u + tot;
}

/* Mirror a SYN into its peer SYN-ACK: swap MACs/IPs/ports, set SYN|ACK,
 * peer seq, and ack = iss+1. Re-checksums both headers. */
static void t_mk_synack(const uint8_t *syn, uint8_t *sa, uint32_t peer_seq, uint32_t iss, uint16_t lport_raw_hi,
                        uint16_t lport_raw_lo)
{
    unsigned i;
    for (i = 0; i < 14u + 20u + 24u; i++) /* bound: 58 */
        sa[i] = syn[i];
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        sa[i] = syn[6 + i];
        sa[6 + i] = syn[i];
    }
    for (i = 0; i < 4u; i++) /* bound: 4 */
    {
        uint8_t tmp = sa[26 + i];
        sa[26 + i] = sa[30 + i];
        sa[30 + i] = tmp;
    }
    sa[34] = 0u;
    sa[35] = 80u;
    sa[36] = lport_raw_hi;
    sa[37] = lport_raw_lo;
    sa[14 + 20 + 13] = (uint8_t)(TCP_SYN | TCP_ACK);
    sa[38] = (uint8_t)(peer_seq >> 24);
    sa[39] = (uint8_t)(peer_seq >> 16);
    sa[40] = (uint8_t)(peer_seq >> 8);
    sa[41] = (uint8_t)peer_seq;
    sa[42] = (uint8_t)((iss + 1u) >> 24);
    sa[43] = (uint8_t)((iss + 1u) >> 16);
    sa[44] = (uint8_t)((iss + 1u) >> 8);
    sa[45] = (uint8_t)(iss + 1u);
    sa[24] = 0u;
    sa[25] = 0u;
    {
        uint16_t ipck = net_ip_checksum(sa + 14, 20);
        sa[24] = (uint8_t)(ipck >> 8);
        sa[25] = (uint8_t)(ipck & 0xFFu);
    }
    sa[52] = 0u;
    sa[53] = 0u;
    {
        uint32_t rip = (uint32_t)(((uint32_t)sa[26] << 24) | ((uint32_t)sa[27] << 16) | ((uint32_t)sa[28] << 8) |
                                  (uint32_t)sa[29]);
        uint16_t ck = net_tcp_checksum(rip, (uint32_t)NET_IP_SELF, sa + 34, 24);
        sa[52] = (uint8_t)(ck >> 8);
        sa[53] = (uint8_t)(ck & 0xFFu);
    }
}

#include "../userspace/net/arp_cache.c"

/* Task 3 loop-feed replica (mirrors the NET_CLASS_TCP per-entry demux block
 * in userspace/net/v2_main.c: keep the length floor, guard order, and gates
 * identical across the three sites -- the vectors below pin the per-entry
 * contract through this exact call shape). */
static int t_loop_feed(const uint8_t *fr, unsigned flen, uint8_t *rep, unsigned long *rl, uint64_t now)
{
    unsigned dihl;
    unsigned doff;
    uint16_t dport;
    int bs;
    if (flen < 14u + 20u + 14u)
        return -1;
    dihl = (unsigned)(fr[14] & 0x0Fu) * 4u;
    doff = 14u + dihl;
    if (dihl < 20u || flen < (unsigned long)(doff + 4u))
        return -1;
    dport = (uint16_t)(((unsigned)fr[doff + 2] << 8) | (unsigned)fr[doff + 3]);
    bs = net_sock_demux(dport);
    if (bs < 0 || !net_sock_tcp(bs))
        return -1;
    return net_sock_tcp_input_at(bs, fr, flen, rep, rl, now);
}

int main(void)
{
    static const uint8_t gwmac[6] = {0x52u, 0x54u, 0x00u, 0x12u, 0x34u, 0x56u};
    static const uint8_t hello[5] = {'h', 'e', 'l', 'l', 'o'};
    static uint8_t big[537];
    uint8_t syn[14 + 20 + 24];
    uint8_t sa[14 + 20 + 24];
    uint8_t rep[14 + 20 + 20];
    uint8_t fr[14 + 20 + 20 + 537];
    uint8_t buf[600];
    unsigned long synlen = 0, replen = 0;
    unsigned flen;
    uint8_t dmac[6];
    uint32_t rip, iss = 0x01020304u, peer = 0x0A0B0C0Du;
    uint32_t sip = 0;
    uint16_t sport = 0;
    int trunc = -1, n, a, b2;
    unsigned wowner = 0;
    struct net_tcp_conn *t;
    unsigned i;
    for (i = 0; i < sizeof(big); i++) /* bound: 537 */
        big[i] = 0x41u;

    /* ---- Table: TCP is a first-class entry ---- */
    net_stack_init();
    CHECK(net_arp_lookup((uint32_t)NET_IP_GW, dmac) == 0);
    a = net_sock_open(NET_SOCK_TCP, 8080, 1);
    CHECK(a >= 0);
    CHECK(net_sock_open(NET_SOCK_TCP, 8080, 2) < 0); /* duplicate port */
    CHECK(net_sock_open(99, 8100, 1) < 0);           /* bad kind */
    CHECK(net_sock_demux(8080) == a);
    CHECK(net_sock_demux(9999) < 0);
    CHECK(net_sock_owned(a, 1));
    CHECK(!net_sock_owned(a, 2));
    /* CLOSED bind: exactly one TCB, no TX parked. */
    t = net_sock_tcp(a);
    CHECK(t != 0);
    CHECK(t->state == NET_TCP_CLOSED);
    CHECK(net_sock_tcp_bound() == a);
    {
        unsigned long txlen = 0;
        CHECK(net_sock_tcp_tx(&txlen) == 0 && txlen == 0);
    }
    CHECK(net_sock_tcp(-1) == 0);

    /* ---- Handshake: SYN -> SYN-ACK -> ESTABLISHED + pure ACK ---- */
    rip = (uint32_t)NET_IP_GW;
    CHECK(net_sock_tcp_syn(a, dmac, rip, 80u, iss, syn, &synlen) == 0);
    CHECK(t->state == NET_TCP_SYN_SENT && t->snd_nxt == iss + 1u);
    CHECK(synlen == sizeof(syn));
    CHECK(syn[14 + 20 + 13] == (uint8_t)TCP_SYN);
    CHECK(net_ip_checksum(syn + 14, 20) == 0u);
    CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, syn + 34, 24) == 0u);
    CHECK(net_sock_tcp_syn(-1, dmac, rip, 80u, iss, syn, &synlen) < 0);
    /* Send gate: SYN_SENT emits nothing, advances nothing. */
    {
        uint32_t snd0 = t->snd_nxt;
        unsigned long l0 = 0;
        CHECK(net_sock_send(a, hello, sizeof(hello)) < 0);
        CHECK(t->snd_nxt == snd0);
        CHECK(net_sock_tcp_tx(&l0) == 0 && l0 == 0);
    }
    t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x90u);
    CHECK(net_sock_tcp_input(a, sa, sizeof(sa), rep, &replen) == 1);
    CHECK(t->state == NET_TCP_ESTABLISHED && t->irs == peer);
    CHECK(replen == sizeof(rep));
    CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
    CHECK(rep[42] == (uint8_t)((peer + 1u) >> 24) && rep[43] == (uint8_t)((peer + 1u) >> 16) &&
          rep[44] == (uint8_t)((peer + 1u) >> 8) && rep[45] == (uint8_t)(peer + 1u)); /* ack = irs+1, full BE */
    CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, rep + 34, 20) == 0u);

    /* ---- Send seam: one in-order MSS-capped segment ---- */
    {
        uint32_t snd0 = t->snd_nxt;
        unsigned long txlen = 0;
        const uint8_t *tx;
        CHECK(net_sock_send(a, hello, sizeof(hello)) == (int)sizeof(hello));
        CHECK(t->snd_nxt == snd0 + 5u);
        tx = net_sock_tcp_tx(&txlen);
        CHECK(tx != 0 && txlen == 14u + 20u + 20u + sizeof(hello));
        CHECK(tx[12] == 0x08u && tx[13] == 0x00u);
        CHECK(tx[14 + 9] == IP_PROTO_TCP);
        CHECK(tx[14 + 20 + 13] == (uint8_t)(TCP_PSH | TCP_ACK));
        CHECK(memcmp(tx + 54, hello, sizeof(hello)) == 0);
        CHECK(net_ip_checksum(tx + 14, 20) == 0u);
        CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, tx + 34, 20 + sizeof(hello)) == 0u);
        /* Oversize (> MSS 536) fails closed: no advance. */
        CHECK(net_sock_send(a, big, sizeof(big)) < 0);
        CHECK(t->snd_nxt == snd0 + 5u);
    }
    /* Multi-TCB: second concurrent TCP open binds its own entry (RFC 793
     * one state machine per connection). a stays ESTABLISHED on 8080;
     * 8081 establishes alongside with independent snd_nxt. */
    b2 = net_sock_open(NET_SOCK_TCP, 8081, 2);
    CHECK(b2 >= 0);
    CHECK(net_sock_demux(8081) == b2);
    {
        struct net_tcp_conn *t2;
        uint32_t iss2 = 0x0A0B0C0Du;
        unsigned long synlen2 = 0;
        uint8_t syn2[14 + 20 + 24];
        uint8_t sa2[14 + 20 + 24];
        unsigned long replen2 = 0;
        t2 = net_sock_tcp(b2);
        CHECK(t2 != 0);
        CHECK(t2 != t);
        CHECK(t2->state == NET_TCP_CLOSED);
        CHECK(net_sock_tcp_bound() == a); /* first live entry */
        CHECK(net_sock_tcp_syn(b2, dmac, rip, 80u, iss2, syn2, &synlen2) == 0);
        CHECK(t2->state == NET_TCP_SYN_SENT && t2->snd_nxt == iss2 + 1u);
        CHECK(t->state == NET_TCP_ESTABLISHED); /* a untouched by b2 SYN */
        t_mk_synack(syn2, sa2, peer, iss2, 0x1Fu, 0x91u);
        CHECK(net_sock_tcp_input(b2, sa2, sizeof(sa2), rep, &replen2) == 1);
        CHECK(t2->state == NET_TCP_ESTABLISHED);
        CHECK(t2->snd_nxt == iss2 + 1u);
        CHECK(t->snd_nxt != t2->snd_nxt); /* independent seq */
        /* Close of one leaves the other live with waiter intact. */
        CHECK(net_waiter_arm(a, 1, 1000, 50) == 0);
        CHECK(net_sock_close(b2) == 0);
        CHECK(net_sock_tcp(b2) == 0);
        CHECK(net_sock_demux(8081) < 0);
        t = net_sock_tcp(a);
        CHECK(t != 0 && t->state == NET_TCP_ESTABLISHED);
        CHECK(net_sock_tcp_bound() == a);
        CHECK(net_waiter_match(8080, &wowner) == a);
        CHECK(wowner == 1);
        net_waiter_clear(a);
    }
    /* ---- Abortive close: RST|ACK + immediate release ---- */
    {
        int ab;
        struct net_tcp_conn *ta;
        uint8_t syna[14 + 20 + 24], saa[14 + 20 + 24];
        unsigned long synlen3 = 0, replen3 = 0, txlen3 = 0;
        const uint8_t *txa;
        ab = net_sock_open(NET_SOCK_TCP, 8095, 5);
        CHECK(ab >= 0);
        ta = net_sock_tcp(ab);
        CHECK(ta != 0 && ta->state == NET_TCP_CLOSED);
        /* A never-connected entry has no RST to send; the caller still owns
         * the release, so the seam fails closed instead of inventing a frame. */
        CHECK(net_sock_abort(ab) < 0);
        CHECK(net_sock_abort(-1) < 0);
        CHECK(net_sock_tcp_syn(ab, dmac, rip, 80u, 0x11223344u, syna, &synlen3) == 0);
        t_mk_synack(syna, saa, peer, 0x11223344u, 0x1Fu, 0x9Fu);
        CHECK(net_sock_tcp_input(ab, saa, sizeof(saa), rep, &replen3) == 1);
        CHECK(ta->state == NET_TCP_ESTABLISHED);
        /* One header-only RST|ACK, checksummed like every other frame, and no
         * sequence number consumed (RST is seq-free). */
        {
            uint32_t snd0 = ta->snd_nxt;
            CHECK(net_sock_abort(ab) == 0);
            CHECK(ta->snd_nxt == snd0);
            txa = net_sock_tcp_tx_for(ab, &txlen3);
            CHECK(txa != 0 && txlen3 == 54u);
            CHECK(txa[14 + 9] == IP_PROTO_TCP);
            CHECK(txa[14 + 20 + 13] == (uint8_t)(TCP_RST | TCP_ACK));
            CHECK(net_ip_checksum(txa + 14, 20) == 0u);
            CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, txa + 34, 20) == 0u);
        }
        /* The release is the ordinary close: the port rebinds at once, which
         * a graceful close cannot promise inside its 2MSL linger. */
        CHECK(net_sock_close(ab) == 0);
        CHECK(net_sock_tcp(ab) == 0);
        CHECK(net_sock_demux(8095) < 0);
        ab = net_sock_open(NET_SOCK_TCP, 8095, 6);
        CHECK(ab >= 0);
        CHECK(net_sock_close(ab) == 0);
    }
    /* Fair-share: 4 concurrent TCP opens hold; 5th fails closed. */
    {
        int e1, e2, e3;
        e1 = net_sock_open(NET_SOCK_TCP, 8081, 2);
        CHECK(e1 >= 0);
        e2 = net_sock_open(NET_SOCK_TCP, 8082, 2);
        CHECK(e2 >= 0);
        e3 = net_sock_open(NET_SOCK_TCP, 8083, 2);
        CHECK(e3 >= 0);
        CHECK(net_sock_open(NET_SOCK_TCP, 8084, 2) < 0);
        CHECK(net_sock_demux(8084) < 0);
        CHECK(net_sock_close(e1) == 0);
        CHECK(net_sock_close(e2) == 0);
        CHECK(net_sock_close(e3) == 0);
        t = net_sock_tcp(a);
        CHECK(t != 0 && t->state == NET_TCP_ESTABLISHED);
        CHECK(net_sock_tcp_bound() == a);
    }

    /* ---- RX demux: in-order PSH/ACK queues, wakes the waiter once ---- */
    {
        uint32_t rcv0 = t->rcv_nxt, snd0 = t->snd_nxt;
        unsigned long alen = 0;
        const uint8_t *ackf;
        CHECK(net_waiter_arm(a, 1, 1000, 50) == 0);
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8080u, rcv0, snd0, (uint8_t)(TCP_PSH | TCP_ACK), hello, sizeof(hello));
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        CHECK(t->rcv_nxt == rcv0 + sizeof(hello));
        CHECK(t->snd_nxt == snd0); /* RX never advances snd_nxt */
        CHECK(net_waiter_match(8080, &wowner) == a);
        CHECK(wowner == 1);
        trunc = -1;
        sip = 0;
        sport = 0;
        n = net_tcp_recv_from(8080, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == (int)sizeof(hello));
        CHECK(trunc == 0);
        CHECK(sip == rip && sport == 80u);
        CHECK(memcmp(buf, hello, sizeof(hello)) == 0);
        net_waiter_clear(a);
        CHECK(net_waiter_match(8080, &wowner) < 0);
        /* Parked ACK covers the new rcv_nxt, clears exactly once. */
        ackf = net_tcp_ack_tx_for(8080, &alen);
        CHECK(ackf != 0 && alen == 14u + 20u + 20u);
        CHECK(ackf[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(ackf[42] == (uint8_t)(t->rcv_nxt >> 24) && ackf[43] == (uint8_t)(t->rcv_nxt >> 16) &&
              ackf[44] == (uint8_t)(t->rcv_nxt >> 8) && ackf[45] == (uint8_t)t->rcv_nxt);
        net_tcp_ack_clear_for(8080);
        ackf = net_tcp_ack_tx_for(8080, &alen);
        CHECK(ackf == 0 && alen == 0);
        /* Duplicate drops: no double delivery. */
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        CHECK(t->rcv_nxt == rcv0 + sizeof(hello));
        CHECK(net_tcp_recv_from(8080, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        /* Unbound dport: classified TCP, never queued. */
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 9999u, rcv0, snd0, (uint8_t)(TCP_PSH | TCP_ACK), hello, sizeof(hello));
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        CHECK(net_tcp_recv_from(9999, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
    }

    /* ---- RST aborts to CLOSED, disarms the waiter, frees the bind ---- */
    CHECK(net_sock_close(a) == 0);
    CHECK(net_sock_tcp_bound() < 0);
    CHECK(net_sock_close(a) < 0); /* double close fails */
    b2 = net_sock_open(NET_SOCK_TCP, 8081, 2);
    CHECK(b2 >= 0);
    CHECK(net_sock_tcp_bound() == b2);
    t = net_sock_tcp(b2);
    CHECK(t != 0 && t->state == NET_TCP_CLOSED);
    CHECK(net_sock_tcp_syn(b2, dmac, rip, 80u, iss, syn, &synlen) == 0);
    CHECK(t->state == NET_TCP_SYN_SENT);
    t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x91u);
    sa[14 + 20 + 13] = (uint8_t)(TCP_RST | TCP_ACK);
    sa[52] = 0u;
    sa[53] = 0u;
    {
        uint32_t rsp = (uint32_t)(((uint32_t)sa[26] << 24) | ((uint32_t)sa[27] << 16) | ((uint32_t)sa[28] << 8) |
                                  (uint32_t)sa[29]);
        uint16_t ck = net_tcp_checksum(rsp, (uint32_t)NET_IP_SELF, sa + 34, 24);
        sa[52] = (uint8_t)(ck >> 8);
        sa[53] = (uint8_t)(ck & 0xFFu);
    }
    CHECK(net_waiter_arm(b2, 2, 1000, 50) == 0);
    CHECK(net_sock_tcp_input(b2, sa, sizeof(sa), rep, &replen) == 0);
    CHECK(t->state == NET_TCP_CLOSED);
    CHECK(net_waiter_match(8081, &wowner) < 0);
    CHECK(net_sock_send(b2, hello, sizeof(hello)) < 0); /* CLOSED gate */
    CHECK(net_sock_close(b2) == 0);
    CHECK(net_sock_tcp_bound() < 0);

    /* ---- Active close: S_CLOSE equivalent enters FIN_WAIT (RFC 793 section 3.5) ---- */
    {
        int c2, c3;
        uint32_t sndf;
        unsigned long flen2 = 0;
        const uint8_t *fin;
        CHECK(net_sock_fin_close(-1) < 0);
        c2 = net_sock_open(NET_SOCK_TCP, 8090, 3);
        CHECK(c2 >= 0);
        t = net_sock_tcp(c2);
        CHECK(t != 0 && t->state == NET_TCP_CLOSED);
        CHECK(t->retry_count == 0u && t->retry_deadline == 0u);
        CHECK(net_sock_fin_close(c2) < 0); /* CLOSED gate: nothing emitted */
        CHECK(t->state == NET_TCP_CLOSED);
        CHECK(net_sock_tcp_syn(c2, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x9Au);
        CHECK(net_sock_tcp_input(c2, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        sndf = t->snd_nxt;
        /* S_CLOSE equivalent: FIN parks, FIN_WAIT holds the bind. */
        CHECK(net_sock_fin_close(c2) == 0);
        CHECK(t->state == NET_TCP_FIN_WAIT);
        CHECK(t->retry_count == 0u && t->retry_deadline == 0u);
        CHECK(t->snd_nxt == sndf + 1u); /* FIN consumes one sequence number */
        fin = net_sock_tcp_tx(&flen2);
        CHECK(fin != 0 && flen2 == 14u + 20u + 20u);
        CHECK(fin[14 + 20 + 13] == (uint8_t)(TCP_FIN | TCP_ACK));
        CHECK(fin[38] == (uint8_t)(sndf >> 24) && fin[39] == (uint8_t)(sndf >> 16) && fin[40] == (uint8_t)(sndf >> 8) &&
              fin[41] == (uint8_t)sndf);
        CHECK(fin[42] == (uint8_t)(t->rcv_nxt >> 24) && fin[43] == (uint8_t)(t->rcv_nxt >> 16) &&
              fin[44] == (uint8_t)(t->rcv_nxt >> 8) && fin[45] == (uint8_t)t->rcv_nxt);
        CHECK(net_ip_checksum(fin + 14, 20) == 0u);
        CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, fin + 34, 20) == 0u);
        CHECK(net_sock_tcp_bound() == c2); /* bind held in FIN_WAIT */
        /* Per-socket table: an unrelated open binds its own entry. */
        {
            int extra = net_sock_open(NET_SOCK_TCP, 8091, 4);
            CHECK(extra >= 0);
            CHECK(net_sock_tcp(extra) != 0);
            CHECK(net_sock_tcp(c2) == t);
            CHECK(net_sock_close(extra) == 0);
        }
        CHECK(net_sock_send(c2, hello, sizeof(hello)) < 0); /* FIN_WAIT: no new data */
        /* RST in FIN_WAIT aborts to CLOSED and disarms the waiter. */
        CHECK(net_waiter_arm(c2, 3, 1000, 50) == 0);
        sa[14 + 20 + 13] = (uint8_t)(TCP_RST | TCP_ACK);
        sa[52] = 0u;
        sa[53] = 0u;
        {
            uint32_t rsp = (uint32_t)(((uint32_t)sa[26] << 24) | ((uint32_t)sa[27] << 16) | ((uint32_t)sa[28] << 8) |
                                      (uint32_t)sa[29]);
            uint16_t ck = net_tcp_checksum(rsp, (uint32_t)NET_IP_SELF, sa + 34, 24);
            sa[52] = (uint8_t)(ck >> 8);
            sa[53] = (uint8_t)(ck & 0xFFu);
        }
        CHECK(net_sock_tcp_input(c2, sa, sizeof(sa), rep, &replen) == 0);
        CHECK(t->state == NET_TCP_CLOSED);
        CHECK(t->retry_count == 0u && t->retry_deadline == 0u);
        CHECK(net_waiter_match(8090, &wowner) < 0);
        CHECK(net_sock_close(c2) == 0);
        CHECK(net_sock_tcp_bound() < 0);
        /* Reopened socket starts with zeroed retry state (no leaked deadline). */
        c3 = net_sock_open(NET_SOCK_TCP, 8092, 3);
        CHECK(c3 >= 0);
        t = net_sock_tcp(c3);
        CHECK(t != 0 && t->state == NET_TCP_CLOSED);
        CHECK(t->retry_count == 0u && t->retry_deadline == 0u);
        CHECK(net_sock_close(c3) == 0);
    }

    /* ---- Task 3 peer-ACK close (RFC 793 section 3.5 FIN-WAIT-1/2,
     * single-TCB slice): FIN->ACK and FIN->FIN-ACK enter TIME_WAIT
     * exactly once (no reply frame, linger stamped, waiter held armed
     * across entry for the Task 3 loop wake); a duplicate FIN
     * in TIME_WAIT re-ACKs with no second close; an early FIN-ACK (peer
     * closing before our FIN is ACKed) still closes once; a stale ACK
     * holds FIN_WAIT with the FIN retry untouched ---- */
    {
        int c4;
        uint32_t sndf;
        unsigned long rl2 = 0;
        /* FIN -> pure covering ACK closes. */
        c4 = net_sock_open(NET_SOCK_TCP, 8093, 3);
        CHECK(c4 >= 0);
        t = net_sock_tcp(c4);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c4, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x9Du);
        CHECK(net_sock_tcp_input(c4, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        CHECK(net_sock_fin_close(c4) == 0);
        CHECK(t->state == NET_TCP_FIN_WAIT);
        sndf = t->snd_nxt;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8093u, t->rcv_nxt, sndf, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 0);
        CHECK(rl2 == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == NET_TCP_TIME_WAIT_TICKS && t->retry_count == 0u);
        /* Duplicate ACK in TIME_WAIT: drops, holds, no re-close. */
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == NET_TCP_TIME_WAIT_TICKS && t->retry_count == 0u);
        CHECK(net_sock_close(c4) == 0);
        CHECK(net_sock_tcp_bound() < 0);
        /* FIN -> FIN-ACK closes; duplicate FIN re-ACKs with no second
         * close (waiter held armed: the loop wakes it once, Task 3). */
        c4 = net_sock_open(NET_SOCK_TCP, 8094, 3);
        CHECK(c4 >= 0);
        t = net_sock_tcp(c4);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c4, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x9Eu);
        CHECK(net_sock_tcp_input(c4, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(net_sock_fin_close(c4) == 0);
        sndf = t->snd_nxt;
        CHECK(net_waiter_arm(c4, 3, 1000, 50) == 0);
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8094u, t->rcv_nxt, sndf, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == NET_TCP_TIME_WAIT_TICKS && t->retry_count == 0u);
        CHECK(net_waiter_match(8094, &wowner) == c4);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 1);
        CHECK(rl2 == sizeof(rep));
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(net_waiter_match(8094, &wowner) == c4);
        /* R3.6/N2: Ethernet pads the 54-byte FIN-ACK to 60. The seam must
         * checksum the IP total length (40), not the wire length (60):
         * wire length changes the pseudo-header length, so the padded
         * duplicate FIN used to fail the checksum and drop instead of
         * re-ACKing. */
        {
            uint8_t padded[60];
            CHECK(flen == 54);
            memcpy(padded, fr, flen);
            memset(padded + flen, 0, sizeof(padded) - flen);
            CHECK(net_sock_tcp_input(c4, padded, sizeof(padded), rep, &rl2) == 1);
            CHECK(rl2 == sizeof(rep));
            CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        }
        CHECK(net_sock_close(c4) == 0);
        /* Early FIN-ACK (ack covers only the pre-FIN edge: the peer had
         * not seen our FIN) still closes exactly once. */
        c4 = net_sock_open(NET_SOCK_TCP, 8095, 3);
        CHECK(c4 >= 0);
        t = net_sock_tcp(c4);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c4, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x9Fu);
        CHECK(net_sock_tcp_input(c4, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(net_sock_fin_close(c4) == 0);
        sndf = t->snd_nxt;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8095u, t->rcv_nxt, sndf - 1u, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 1);
        CHECK(rl2 == sizeof(rep));
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(net_sock_close(c4) == 0);
        /* Stale pure ACK (pre-FIN edge, no FIN flag) holds FIN_WAIT with
         * the armed FIN retry untouched; the covering ACK then closes. */
        c4 = net_sock_open(NET_SOCK_TCP, 8096, 3);
        CHECK(c4 >= 0);
        t = net_sock_tcp(c4);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c4, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA0u);
        CHECK(net_sock_tcp_input(c4, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(net_sock_fin_close(c4) == 0);
        sndf = t->snd_nxt;
        CHECK(net_sock_tcp_retry_arm(c4, 1000, 50) == 0);
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8096u, t->rcv_nxt, sndf - 1u, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 0);
        CHECK(t->state == NET_TCP_FIN_WAIT);
        CHECK(t->retry_deadline == 1050u && t->retry_count == 0u);
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8096u, t->rcv_nxt, sndf, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == NET_TCP_TIME_WAIT_TICKS && t->retry_count == 0u);
        CHECK(net_sock_close(c4) == 0);
        CHECK(net_sock_tcp_bound() < 0);
        /* RST in ESTABLISHED aborts at once (the loop feeds RST frames to
         * the seam first): CLOSED, retry disarmed, waiter disarmed for the
         * single S_ERR wake. */
        c4 = net_sock_open(NET_SOCK_TCP, 8097, 3);
        CHECK(c4 >= 0);
        t = net_sock_tcp(c4);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c4, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA1u);
        CHECK(net_sock_tcp_input(c4, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        CHECK(net_waiter_arm(c4, 3, 1000, 50) == 0);
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8097u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_RST | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c4, fr, flen, rep, &rl2) == 0);
        CHECK(t->state == NET_TCP_CLOSED);
        CHECK(t->retry_deadline == 0u && t->retry_count == 0u);
        CHECK(net_waiter_match(8097, &wowner) < 0);
        CHECK(net_sock_close(c4) == 0);
        CHECK(net_sock_tcp_bound() < 0);
    }

    /* ---- Passive close: ESTABLISHED FIN -> CLOSE_WAIT, data preserved
     * (RFC 793 section 3.5, single-TCB slice): an in-order peer FIN enters
     * CLOSE_WAIT with rcv_nxt + 1 and an immediate pure ACK parked (rc 1);
     * bytes queued before the FIN stay deliverable intact; S_SEND in
     * CLOSE_WAIT fails closed with snd_nxt untouched. Strict in-order:
     * an off-window FIN drops with ESTABLISHED held (no close, no reply).
     * Piggybacked FIN payload is out of scope: vectors queue PSH bytes
     * first, then send a header-only FIN. ---- */
    {
        int c5;
        uint32_t rcv0, snd0;
        unsigned long rl3 = 0;
        unsigned long alen = 0;
        const uint8_t *ackf;
        c5 = net_sock_open(NET_SOCK_TCP, 8098, 3);
        CHECK(c5 >= 0);
        t = net_sock_tcp(c5);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c5, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA2u);
        CHECK(net_sock_tcp_input(c5, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        CHECK(NET_TCP_CLOSE_WAIT == 4);
        /* Queue 5 stream bytes first (in-order PSH|ACK via the stack). */
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8098u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_PSH | TCP_ACK), hello,
                        sizeof(hello));
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        rcv0 = t->rcv_nxt;
        snd0 = t->snd_nxt;
        CHECK(rcv0 == peer + 1u + (uint32_t)sizeof(hello));
        ackf = net_tcp_ack_tx_for(8098, &alen);
        CHECK(ackf != 0 && alen == 14u + 20u + 20u);
        net_tcp_ack_clear_for(8098);
        /* In-order header-only peer FIN via the seam: CLOSE_WAIT + ACK. */
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8098u, rcv0, snd0, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c5, fr, flen, rep, &rl3) == 1);
        CHECK(rl3 == sizeof(rep));
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        CHECK(t->rcv_nxt == rcv0 + 1u);
        CHECK(t->snd_nxt == snd0);
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(rep[38] == (uint8_t)(snd0 >> 24) && rep[39] == (uint8_t)(snd0 >> 16) && rep[40] == (uint8_t)(snd0 >> 8) &&
              rep[41] == (uint8_t)snd0);
        CHECK(rep[42] == (uint8_t)((rcv0 + 1u) >> 24) && rep[43] == (uint8_t)((rcv0 + 1u) >> 16) &&
              rep[44] == (uint8_t)((rcv0 + 1u) >> 8) && rep[45] == (uint8_t)(rcv0 + 1u));
        CHECK(net_ip_checksum(rep + 14, 20) == 0u);
        CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, rep + 34, 20) == 0u);
        /* Queued bytes drain intact after the close. */
        trunc = -1;
        sip = 0;
        sport = 0;
        n = net_tcp_recv_from(8098, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == (int)sizeof(hello));
        CHECK(trunc == 0);
        CHECK(sip == rip && sport == 80u);
        CHECK(memcmp(buf, hello, sizeof(hello)) == 0);
        /* Send gate: CLOSE_WAIT rejects with snd_nxt untouched. */
        {
            uint32_t snd1 = t->snd_nxt;
            CHECK(net_sock_send(c5, hello, sizeof(hello)) < 0);
            CHECK(t->snd_nxt == snd1);
            CHECK(t->state == NET_TCP_CLOSE_WAIT);
        }
        CHECK(net_sock_close(c5) == 0);
        CHECK(net_sock_tcp_bound() < 0);
        /* Off-window FIN drops: ESTABLISHED held, nothing emitted. */
        c5 = net_sock_open(NET_SOCK_TCP, 8099, 3);
        CHECK(c5 >= 0);
        t = net_sock_tcp(c5);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c5, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA3u);
        CHECK(net_sock_tcp_input(c5, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        rcv0 = t->rcv_nxt;
        snd0 = t->snd_nxt;
        rl3 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8099u, rcv0 + 7u, snd0, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c5, fr, flen, rep, &rl3) == 0);
        CHECK(rl3 == 0);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        CHECK(t->rcv_nxt == rcv0);
        CHECK(t->snd_nxt == snd0);
        CHECK(net_sock_close(c5) == 0);
        CHECK(net_sock_tcp_bound() < 0);
    }

    /* ---- Task 3 ESTABLISHED FIN routing + duplicate-FIN re-ACK (RFC 793
     * section 3.5 passive close; carried ruling): the wire FIN never enters
     * the data queue (stack.c classifies without queueing, so the UDP carve
     * stays blind); the seam consumes it once (CLOSE_WAIT + pure ACK, the
     * v2_main ESTABLISHED leg's feed) and re-ACKs retransmits without
     * re-closing (CLOSE_WAIT and LAST_ACK hold, retry untouched); drained
     * recv answers EMPTY (S_EMPTY analog); an RST abort clears the waiter
     * once (the loop's single S_ERR analog). ---- */
    {
        int c6;
        uint32_t rcv0, snd0, rcv1;
        unsigned long rl4 = 0, alen = 0;
        const uint8_t *ackf;
        c6 = net_sock_open(NET_SOCK_TCP, 8100, 3);
        CHECK(c6 >= 0);
        t = net_sock_tcp(c6);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c6, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA4u);
        CHECK(net_sock_tcp_input(c6, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        /* Queue 5 stream bytes via the wire RX path first. */
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_PSH | TCP_ACK), hello,
                        sizeof(hello));
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        rcv0 = t->rcv_nxt;
        snd0 = t->snd_nxt;
        ackf = net_tcp_ack_tx_for(8100, &alen);
        CHECK(ackf != 0 && alen == 14u + 20u + 20u);
        net_tcp_ack_clear_for(8100);
        /* Wire FIN via the stack: classified TCP, never queued as data. */
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, rcv0, snd0, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        CHECK(t->state == NET_TCP_ESTABLISHED); /* the stack alone never closes */
        CHECK(t->rcv_nxt == rcv0);              /* the FIN is never queued as data */
        CHECK(net_udp_recv_from(8100, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        CHECK(net_udp_recv(buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY)); /* UDP carve blind */
        /* The seam consumes the FIN once (the v2_main ESTABLISHED feed). */
        rl4 = 0;
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(rl4 == sizeof(rep));
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        rcv1 = t->rcv_nxt;
        CHECK(rcv1 == rcv0 + 1u);
        CHECK(t->snd_nxt == snd0);
        /* Queued bytes drain intact; drained recv answers EMPTY. */
        trunc = -1;
        sip = 0;
        sport = 0;
        n = net_tcp_recv_from(8100, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == (int)sizeof(hello));
        CHECK(trunc == 0);
        CHECK(sip == rip && sport == 80u);
        CHECK(memcmp(buf, hello, sizeof(hello)) == 0);
        CHECK(net_tcp_recv_from(8100, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        /* Duplicate FIN (retransmit, seq == rcv_nxt - 1): re-ACK, hold. */
        rl4 = 0;
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(rl4 == sizeof(rep));
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        CHECK(t->rcv_nxt == rcv1);
        CHECK(t->snd_nxt == snd0);
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(rep[38] == (uint8_t)(snd0 >> 24) && rep[39] == (uint8_t)(snd0 >> 16) && rep[40] == (uint8_t)(snd0 >> 8) &&
              rep[41] == (uint8_t)snd0);
        CHECK(rep[42] == (uint8_t)(rcv1 >> 24) && rep[43] == (uint8_t)(rcv1 >> 16) && rep[44] == (uint8_t)(rcv1 >> 8) &&
              rep[45] == (uint8_t)rcv1);
        CHECK(net_ip_checksum(rep + 14, 20) == 0u);
        CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, rep + 34, 20) == 0u);
        /* Second duplicate: same re-ACK, still held, never a second close. */
        rl4 = 0;
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(rl4 == sizeof(rep));
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        CHECK(t->rcv_nxt == rcv1);
        /* Off-window FIN in CLOSE_WAIT: drops, holds, no reply. */
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, rcv0 + 7u, snd0, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 0);
        CHECK(rl4 == 0);
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        CHECK(t->rcv_nxt == rcv1);
        /* Our FIN parks LAST_ACK; its retry budget is fresh for the check. */
        CHECK(net_sock_fin_close(c6) == 0);
        CHECK(t->state == NET_TCP_LAST_ACK);
        CHECK(net_sock_tcp_retry_arm(c6, 1000, 50) == 0);
        /* Duplicate peer FIN in LAST_ACK: re-ACK, hold, retry untouched. */
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, rcv1 - 1u, snd0, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(rl4 == sizeof(rep));
        CHECK(t->state == NET_TCP_LAST_ACK);
        CHECK(t->retry_deadline == 1050u && t->retry_count == 0u);
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(rep[42] == (uint8_t)(rcv1 >> 24) && rep[43] == (uint8_t)(rcv1 >> 16) && rep[44] == (uint8_t)(rcv1 >> 8) &&
              rep[45] == (uint8_t)rcv1);
        CHECK(net_ip_checksum(rep + 14, 20) == 0u);
        CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, rep + 34, 20) == 0u);
        /* Covering ACK of our FIN: the single close into TIME_WAIT. */
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, rcv1, snd0 + 1u, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 0);
        CHECK(rl4 == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == NET_TCP_TIME_WAIT_TICKS && t->retry_count == 0u);
        /* Duplicates in TIME_WAIT hold, no re-close: bare ACKs drop,
         * FINs re-ACK. */
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, rcv1 - 1u, snd0 + 1u, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(rl4 == sizeof(rep));
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(net_sock_close(c6) == 0);
        CHECK(net_sock_tcp_bound() < 0);
        /* Combined duplicate FIN + covering ACK in LAST_ACK: the re-ACK is
         * still parked (the peer missed our ACK of its FIN) and the covering
         * ACK completes the single close at once into TIME_WAIT (linger
         * stamped, waiter held armed for the Task 3 loop wake). */
        c6 = net_sock_open(NET_SOCK_TCP, 8100, 3);
        CHECK(c6 >= 0);
        t = net_sock_tcp(c6);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c6, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA4u);
        CHECK(net_sock_tcp_input(c6, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        rcv1 = t->rcv_nxt;
        snd0 = t->snd_nxt;
        CHECK(net_sock_fin_close(c6) == 0);
        CHECK(t->state == NET_TCP_LAST_ACK);
        CHECK(net_sock_tcp_retry_arm(c6, 1000, 50) == 0);
        CHECK(net_waiter_arm(c6, 3, 1000, 50) == 0);
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8100u, rcv1 - 1u, snd0 + 1u, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(rl4 == sizeof(rep));
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == NET_TCP_TIME_WAIT_TICKS && t->retry_count == 0u);
        CHECK(net_waiter_match(8100, &wowner) == c6);
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(rep[42] == (uint8_t)(rcv1 >> 24) && rep[43] == (uint8_t)(rcv1 >> 16) && rep[44] == (uint8_t)(rcv1 >> 8) &&
              rep[45] == (uint8_t)rcv1);
        CHECK(net_ip_checksum(rep + 14, 20) == 0u);
        CHECK(net_tcp_checksum((uint32_t)NET_IP_SELF, rip, rep + 34, 20) == 0u);
        CHECK(net_sock_close(c6) == 0);
        CHECK(net_sock_tcp_bound() < 0);
        /* RST in ESTABLISHED aborts at once and clears the waiter exactly
         * once (the loop wakes it with a single S_ERR off this edge). */
        c6 = net_sock_open(NET_SOCK_TCP, 8101, 3);
        CHECK(c6 >= 0);
        t = net_sock_tcp(c6);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c6, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA5u);
        CHECK(net_sock_tcp_input(c6, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        CHECK(net_waiter_arm(c6, 3, 1000, 50) == 0);
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8101u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_RST | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 0);
        CHECK(t->state == NET_TCP_CLOSED);
        CHECK(net_waiter_match(8101, &wowner) < 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 0); /* repeat: still no waiter */
        CHECK(net_waiter_match(8101, &wowner) < 0);
        CHECK(net_sock_close(c6) == 0);
        /* RST in CLOSE_WAIT aborts the same way (waiter cleared once). */
        c6 = net_sock_open(NET_SOCK_TCP, 8102, 3);
        CHECK(c6 >= 0);
        t = net_sock_tcp(c6);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(c6, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA6u);
        CHECK(net_sock_tcp_input(c6, sa, sizeof(sa), rep, &replen) == 1);
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8102u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 1);
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        CHECK(net_waiter_arm(c6, 3, 1000, 50) == 0);
        rl4 = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8102u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_RST | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(c6, fr, flen, rep, &rl4) == 0);
        CHECK(t->state == NET_TCP_CLOSED);
        CHECK(t->retry_deadline == 0u && t->retry_count == 0u);
        CHECK(net_waiter_match(8102, &wowner) < 0);
        CHECK(net_sock_close(c6) == 0);
        CHECK(net_sock_tcp_bound() < 0);
    }

    /* ---- TIME_WAIT entry from both closes (RFC 793 section 3.5 linger):
     * FIN covering-ACK (active) and LAST_ACK covering-ACK (passive) both
     * land in TIME_WAIT (not CLOSED) with retry_deadline = now + 2MSL and
     * no reply parked; S_SEND in TIME_WAIT answers -1 with snd_nxt
     * untouched. ---- */
    {
        int ca, cp;
        uint32_t sndw;
        uint64_t tnow = 5000u;
        unsigned long rlw = 0;
        CHECK(NET_TCP_TIME_WAIT == 6);
        /* Active path: ESTABLISHED -> FIN_WAIT -> covering ACK -> TIME_WAIT. */
        ca = net_sock_open(NET_SOCK_TCP, 8103, 7);
        CHECK(ca >= 0);
        t = net_sock_tcp(ca);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(ca, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA7u);
        CHECK(net_sock_tcp_input(ca, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        CHECK(net_sock_fin_close(ca) == 0);
        CHECK(t->state == NET_TCP_FIN_WAIT);
        sndw = t->snd_nxt;
        rlw = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8103u, t->rcv_nxt, sndw, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input_at(ca, fr, flen, rep, &rlw, tnow) == 0);
        CHECK(rlw == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == tnow + NET_TCP_TIME_WAIT_TICKS);
        CHECK(t->retry_count == 0u);
        {
            uint32_t snd1 = t->snd_nxt;
            CHECK(net_sock_send(ca, hello, sizeof(hello)) < 0);
            CHECK(t->snd_nxt == snd1);
            CHECK(t->state == NET_TCP_TIME_WAIT);
        }
        CHECK(net_sock_close(ca) == 0);
        /* Passive path: CLOSE_WAIT -> LAST_ACK -> covering ACK -> TIME_WAIT. */
        cp = net_sock_open(NET_SOCK_TCP, 8104, 7);
        CHECK(cp >= 0);
        t = net_sock_tcp(cp);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(cp, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA8u);
        CHECK(net_sock_tcp_input(cp, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        rlw = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8104u, t->rcv_nxt, t->snd_nxt, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(net_sock_tcp_input(cp, fr, flen, rep, &rlw) == 1);
        CHECK(t->state == NET_TCP_CLOSE_WAIT);
        CHECK(net_sock_fin_close(cp) == 0);
        CHECK(t->state == NET_TCP_LAST_ACK);
        sndw = t->snd_nxt;
        rlw = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8104u, t->rcv_nxt, sndw, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input_at(cp, fr, flen, rep, &rlw, tnow) == 0);
        CHECK(rlw == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(t->retry_deadline == tnow + NET_TCP_TIME_WAIT_TICKS);
        CHECK(t->retry_count == 0u);
        {
            uint32_t snd1 = t->snd_nxt;
            CHECK(net_sock_send(cp, hello, sizeof(hello)) < 0);
            CHECK(t->snd_nxt == snd1);
            CHECK(t->state == NET_TCP_TIME_WAIT);
        }
        CHECK(net_sock_close(cp) == 0);
        CHECK(net_sock_tcp_bound() < 0);
    }

    /* ---- TIME_WAIT Task 3: waiter S_ERR-on-entry contract, RST skip,
     * drained recv (RFC 793 section 3.5): a waiter armed pre-close stays
     * armed across entry (the loop owes it exactly one S_ERR, then
     * clears: no double wake); the linger expiry itself never wakes;
     * RST during linger aborts to CLOSED silently (no ACK parked);
     * drained recv answers EMPTY. ---- */
    {
        int cw;
        uint32_t sndw;
        uint64_t tnow = 9000u, dl;
        unsigned long rlw = 0, alen = 0;
        unsigned owner = 0;
        int had = 0;
        const uint8_t *ackf;
        cw = net_sock_open(NET_SOCK_TCP, 8105, 3);
        CHECK(cw >= 0);
        t = net_sock_tcp(cw);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(cw, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xA9u);
        CHECK(net_sock_tcp_input(cw, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(t->state == NET_TCP_ESTABLISHED);
        CHECK(net_sock_fin_close(cw) == 0);
        CHECK(t->state == NET_TCP_FIN_WAIT);
        sndw = t->snd_nxt;
        CHECK(net_waiter_arm(cw, 3, tnow, 50) == 0);
        rlw = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8105u, t->rcv_nxt, sndw, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input_at(cw, fr, flen, rep, &rlw, tnow) == 0);
        CHECK(rlw == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        dl = tnow + (uint64_t)NET_TCP_TIME_WAIT_TICKS;
        CHECK(t->retry_deadline == dl && t->retry_count == 0u);
        /* Still armed: the loop owes exactly one S_ERR on this entry. */
        CHECK(net_waiter_match(8105, &owner) == cw);
        CHECK(owner == 3u);
        /* The linger expiry itself never wakes (the entry wake is the
         * loop's): one tick before the deadline holds with the waiter
         * untouched. */
        CHECK(net_sock_tcp_retry_poll(dl - 1u, 50u, &owner, &had) == 0 && had == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(net_waiter_match(8105, &owner) == cw);
        /* The loop's single wake: live owner gets S_ERR, then clear;
         * no second wake is ever owed. */
        CHECK(net_sock_owned((long)cw, (unsigned long)owner));
        net_waiter_clear(cw);
        CHECK(net_waiter_match(8105, &owner) < 0);
        /* Drained recv answers EMPTY (S_EMPTY analog), never queued. */
        trunc = -1;
        CHECK(net_tcp_recv_from(8105, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        CHECK(net_sock_close(cw) == 0);
        CHECK(net_sock_tcp_bound() < 0);
        /* RST during linger: the wire demux parks nothing, the seam
         * aborts to CLOSED silently with no ACK parked and the waiter
         * disarmed. */
        net_tcp_ack_clear_for(8105);
        cw = net_sock_open(NET_SOCK_TCP, 8106, 3);
        CHECK(cw >= 0);
        t = net_sock_tcp(cw);
        CHECK(t != 0);
        CHECK(net_sock_tcp_syn(cw, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0xAAu);
        CHECK(net_sock_tcp_input(cw, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(net_sock_fin_close(cw) == 0);
        CHECK(t->state == NET_TCP_FIN_WAIT);
        sndw = t->snd_nxt;
        CHECK(net_waiter_arm(cw, 3, tnow, 50) == 0);
        rlw = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8106u, t->rcv_nxt, sndw, (uint8_t)TCP_ACK, hello, 0);
        CHECK(net_sock_tcp_input_at(cw, fr, flen, rep, &rlw, tnow) == 0);
        CHECK(t->state == NET_TCP_TIME_WAIT);
        CHECK(net_waiter_match(8106, &owner) == cw);
        rlw = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8106u, t->rcv_nxt, sndw, (uint8_t)(TCP_RST | TCP_ACK), hello, 0);
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        ackf = net_tcp_ack_tx_for(8106, &alen);
        CHECK(ackf == 0 && alen == 0);
        CHECK(net_sock_tcp_input(cw, fr, flen, rep, &rlw) == 0);
        CHECK(rlw == 0);
        CHECK(t->state == NET_TCP_CLOSED);
        CHECK(t->retry_deadline == 0u && t->retry_count == 0u);
        CHECK(net_waiter_match(8106, &owner) < 0);
        /* Repeat RST in CLOSED: still quiet, still no waiter. */
        CHECK(net_sock_tcp_input(cw, fr, flen, rep, &rlw) == 0);
        CHECK(rlw == 0);
        CHECK(net_waiter_match(8106, &owner) < 0);
        CHECK(net_sock_close(cw) == 0);
        CHECK(net_sock_tcp_bound() < 0);
    }

    /* ---- Multi-TCB Task 3: per-entry RX feed + close isolation (RFC 793
     * one state machine per connection): B opens first (first bound), then
     * A; an RST for A aborts only A (CLOSED, waiter cleared once for the
     * loop's single S_ERR) while B stays ESTABLISHED with its waiter
     * intact; a FIN for B then closes only B (CLOSE_WAIT + pure ACK) with
     * A undisturbed. Fed through t_loop_feed, the exact call shape of the
     * v2_main RX branch. ---- */
    {
        int eA, eB;
        struct net_tcp_conn *tA, *tB;
        unsigned long rlx = 0;
        uint32_t rcvA, sndA, sndB;
        eB = net_sock_open(NET_SOCK_TCP, 8081, 2);
        CHECK(eB >= 0);
        eA = net_sock_open(NET_SOCK_TCP, 8080, 1);
        CHECK(eA >= 0);
        CHECK(net_sock_tcp_bound() == eB); /* B first bound */
        tA = net_sock_tcp(eA);
        tB = net_sock_tcp(eB);
        CHECK(tA != 0 && tB != 0 && tA != tB);
        CHECK(net_sock_tcp_syn(eB, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x91u);
        CHECK(net_sock_tcp_input(eB, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(tB->state == NET_TCP_ESTABLISHED);
        CHECK(net_sock_tcp_syn(eA, dmac, rip, 80u, iss, syn, &synlen) == 0);
        t_mk_synack(syn, sa, peer, iss, 0x1Fu, 0x90u);
        CHECK(net_sock_tcp_input(eA, sa, sizeof(sa), rep, &replen) == 1);
        CHECK(tA->state == NET_TCP_ESTABLISHED);
        CHECK(net_waiter_arm(eA, 1, 1000, 50) == 0);
        CHECK(net_waiter_arm(eB, 2, 1000, 50) == 0);
        rcvA = tA->rcv_nxt;
        sndA = tA->snd_nxt;
        sndB = tB->snd_nxt;
        /* RST for A: only A aborts; B holds with its waiter. */
        rlx = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8080u, rcvA, sndA, (uint8_t)(TCP_RST | TCP_ACK), hello, 0);
        CHECK(t_loop_feed(fr, flen, rep, &rlx, 1000) == 0);
        CHECK(rlx == 0);
        CHECK(tA->state == NET_TCP_CLOSED);
        CHECK(tA->retry_deadline == 0u && tA->retry_count == 0u);
        CHECK(net_waiter_match(8080, &wowner) < 0); /* A's single S_ERR consumed */
        CHECK(tB->state == NET_TCP_ESTABLISHED);
        CHECK(tB->snd_nxt == sndB && tB->rcv_nxt == peer + 1u);
        CHECK(net_waiter_match(8081, &wowner) == eB);
        CHECK(wowner == 2);
        /* Repeat RST for A: still quiet, B untouched. */
        rlx = 0;
        CHECK(t_loop_feed(fr, flen, rep, &rlx, 1000) == 0);
        CHECK(tB->state == NET_TCP_ESTABLISHED);
        CHECK(net_waiter_match(8081, &wowner) == eB);
        /* FIN for B: only B closes (CLOSE_WAIT + pure ACK); A stays CLOSED. */
        rlx = 0;
        flen = t_mk_tcp(fr, gwmac, rip, 80u, 8081u, tB->rcv_nxt, sndB, (uint8_t)(TCP_FIN | TCP_ACK), hello, 0);
        CHECK(t_loop_feed(fr, flen, rep, &rlx, 1000) == 1);
        CHECK(rlx == sizeof(rep));
        CHECK(tB->state == NET_TCP_CLOSE_WAIT);
        CHECK(tB->rcv_nxt == peer + 1u + 1u);
        CHECK(rep[14 + 20 + 13] == (uint8_t)TCP_ACK);
        CHECK(tA->state == NET_TCP_CLOSED);
        CHECK(net_sock_send(eB, hello, sizeof(hello)) < 0); /* CLOSE_WAIT gate */
        CHECK(net_sock_close(eA) == 0);
        CHECK(net_sock_close(eB) == 0);
        CHECK(net_sock_tcp_bound() < 0);
    }

    /* ---- Fair-share: 4 concurrent opens hold all slots ---- */
    {
        int ids[4];
        unsigned j;
        for (j = 0; j < 4; j++) /* bound: 4 */
        {
            ids[j] = net_sock_open(NET_SOCK_UDP, (uint16_t)(4000 + j), 5);
            CHECK(ids[j] >= 0);
        }
        CHECK(net_sock_open(NET_SOCK_UDP, 5000, 5) < 0);
        for (j = 0; j < 4; j++) /* bound: 4 */
            CHECK(net_sock_close(ids[j]) == 0);
    }

    /* ---- Header validators (tcp_hdr_ok ground truth) ---- */
    {
        uint8_t valid[14 + 20 + 20];
        uint8_t shortf[16];
        memset(valid, 0, sizeof(valid));
        valid[12] = 0x08u;
        valid[13] = 0x00u;
        valid[14] = 0x45u;
        valid[16] = 0u;
        valid[17] = 40u;
        valid[23] = IP_PROTO_TCP;
        valid[14 + 20 + 12] = 0x50u;
        {
            uint16_t ipck = net_ip_checksum(valid + 14, 20);
            valid[24] = (uint8_t)(ipck >> 8);
            valid[25] = (uint8_t)(ipck & 0xFFu);
        }
        {
            uint16_t ck = net_tcp_checksum(0u, 0u, valid + 34, 20);
            valid[50] = (uint8_t)(ck >> 8);
            valid[51] = (uint8_t)(ck & 0xFFu);
        }
        CHECK(tcp_hdr_ok(valid, sizeof(valid)) == 1);
        memset(shortf, 0, sizeof(shortf));
        CHECK(tcp_hdr_ok(shortf, sizeof(shortf)) == 0);
        valid[14 + 20 + 12] = 0x40u; /* data offset 4 < min */
        CHECK(tcp_hdr_ok(valid, sizeof(valid)) == 0);
    }

    puts("PASS: test_tcp");
    return 0;
}
