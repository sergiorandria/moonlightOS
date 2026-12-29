/* tests/test_net_tcp.c - TCP seam vectors for the A3 hardening slice:
 * destination gate, RST window validation (RFC 5961), cumulative-ACK
 * window bookkeeping, peer-MSS/window send caps, FIN_WAIT seq rules,
 * SYN-ACK option walk refusals, and RX overlap trimming. Real code:
 * sock.c + stack.c single TU, same pattern as tests/test_tcp.c (which
 * pins the base handshake/data/close vectors; this file pins only the
 * new contract surfaces so a regression in any one fails here by name). */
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

static const uint8_t t_gwmac[6] = {0x52u, 0x54u, 0x00u, 0x12u, 0x34u, 0x56u};

/* Frame builder with explicit destination IP, window and TCP options. */
static unsigned t_mk(uint8_t *f, const uint8_t *smac, uint32_t sip, uint32_t dip, uint16_t sport, uint16_t dport,
                     uint32_t seq, uint32_t ack, uint8_t flags, uint16_t win, const uint8_t *opts, unsigned optlen,
                     const uint8_t *pay, unsigned paylen)
{
    unsigned tot, i, doff;
    uint16_t ck;
    doff = 20u + optlen;
    tot = 20u + doff + paylen;
    for (i = 0; i < 6; i++)
    {
        f[i] = NET_MAC_SELF[i];
        f[6 + i] = smac[i];
    }
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[14] = 0x45u;
    f[16] = (uint8_t)(tot >> 8);
    f[17] = (uint8_t)(tot & 0xFFu);
    f[20] = 0x40u;
    f[22] = 64u;
    f[23] = IP_PROTO_TCP;
    f[26] = (uint8_t)(sip >> 24);
    f[27] = (uint8_t)(sip >> 16);
    f[28] = (uint8_t)(sip >> 8);
    f[29] = (uint8_t)sip;
    f[30] = (uint8_t)(dip >> 24);
    f[31] = (uint8_t)(dip >> 16);
    f[32] = (uint8_t)(dip >> 8);
    f[33] = (uint8_t)dip;
    f[15] = 0u;
    f[18] = 0u;
    f[19] = 0u;
    f[24] = 0u;
    f[25] = 0u;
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
    f[46] = (uint8_t)((doff / 4u) << 4);
    f[47] = flags;
    f[48] = (uint8_t)(win >> 8);
    f[49] = (uint8_t)(win & 0xFFu);
    for (i = 0; i < optlen; i++)
        f[54 + i] = opts[i];
    for (i = 0; i < paylen; i++)
        f[54 + optlen + i] = pay[i];
    f[50] = 0u;
    f[51] = 0u;
    ck = net_tcp_checksum(sip, dip, f + 34, doff + paylen);
    f[50] = (uint8_t)(ck >> 8);
    f[51] = (uint8_t)(ck & 0xFFu);
    return 14u + tot;
}

#include "../userspace/net/arp_cache.c" /* NET_MAC_SELF / NET_IP_SELF homes */

/* Open + SYN (SYN_SENT) on a fresh port. Returns sock id or -1. */
static int t_synsent(uint16_t port, uint32_t iss)
{
    uint8_t syn[58];
    unsigned long synlen = 0;
    int id = net_sock_open(NET_SOCK_TCP, port, 1);
    if (id < 0)
        return -1;
    if (net_sock_tcp_syn(id, t_gwmac, (uint32_t)NET_IP_GW, 80u, iss, syn, &synlen) != 0)
        return -1;
    return id;
}

int main(void)
{
    static const uint8_t hello[5] = {'h', 'e', 'l', 'l', 'o'};
    uint8_t fr[14 + 20 + 40 + 600];
    uint8_t rep[14 + 20 + 20];
    unsigned long replen;
    unsigned flen;
    struct net_tcp_conn *t;
    int a;
    const uint32_t iss = 0x01020304u, peer = 0x0A0B0C0Du;
    const uint32_t rip = (uint32_t)NET_IP_GW;
    const uint32_t self = (uint32_t)NET_IP_SELF;

    net_stack_init();

    /* ---- Destination gate: SYN-ACK for another host never advances ---- */
    a = t_synsent(8080, iss);
    CHECK(a >= 0);
    t = net_sock_tcp(a);
    /* Discriminating case: TCP checksum computed for pseudo-header dip=self
     * (so the checksum gate passes) but the IP destination rewritten to
     * the gateway afterwards (IP header checksum recomputed). Only the
     * destination gate can drop this segment. */
    flen = t_mk(fr, t_gwmac, rip, self, 80, 8080, peer, iss + 1u,
                (uint8_t)(TCP_SYN | TCP_ACK), 2048u, 0, 0, 0, 0);
    fr[30] = (uint8_t)(rip >> 24);
    fr[31] = (uint8_t)(rip >> 16);
    fr[32] = (uint8_t)(rip >> 8);
    fr[33] = (uint8_t)rip;
    fr[24] = 0u;
    fr[25] = 0u;
    {
        uint16_t ck = net_ip_checksum(fr + 14, 20);
        fr[24] = (uint8_t)(ck >> 8);
        fr[25] = (uint8_t)(ck & 0xFFu);
    }
    CHECK(net_sock_tcp_input(a, fr, flen, rep, &replen) == 0);
    CHECK(t->state == NET_TCP_SYN_SENT);
    /* Same segment addressed to us completes the handshake. */
    flen = t_mk(fr, t_gwmac, rip, self, 80, 8080, peer, iss + 1u,
                (uint8_t)(TCP_SYN | TCP_ACK), 2048u, 0, 0, 0, 0);
    CHECK(net_sock_tcp_input(a, fr, flen, rep, &replen) == 1);
    CHECK(t->state == NET_TCP_ESTABLISHED && t->rcv_nxt == peer + 1u);
    CHECK(t->snd_wnd == 2048u);

    /* ---- SYN-ACK carrying data is refused whole ---- */
    {
        int b = t_synsent(8081, iss);
        struct net_tcp_conn *tb;
        CHECK(b >= 0);
        tb = net_sock_tcp(b);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8081, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, 0, 0, (const uint8_t *)"x", 1);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 0);
        CHECK(tb->state == NET_TCP_SYN_SENT);
        CHECK(net_sock_close(b) == 0); /* NET_TCP_MAX is 4 concurrent */
    }

    /* ---- SYN-ACK MSS option: zero refused, valid learned ---- */
    {
        static const uint8_t badmss[4] = {2u, 4u, 0u, 0u};
        static const uint8_t okmss[4] = {2u, 4u, 0u, 100u};
        static const uint8_t overmss[4] = {2u, 8u, 0u, 100u};
        int b = t_synsent(8082, iss);
        struct net_tcp_conn *tb;
        uint8_t hundred[101];
        unsigned i;
        CHECK(b >= 0);
        tb = net_sock_tcp(b);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8082, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, badmss, 4, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 0);
        CHECK(tb->state == NET_TCP_SYN_SENT && tb->peer_mss == TCP_MSS_DEFAULT);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8082, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, overmss, 4, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 0);
        CHECK(tb->state == NET_TCP_SYN_SENT);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8082, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, okmss, 4, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 1);
        CHECK(tb->state == NET_TCP_ESTABLISHED && tb->peer_mss == 100u);
        for (i = 0; i < sizeof(hundred); i++)
            hundred[i] = 0x41u;
        CHECK(net_sock_send(b, hundred, 101) < 0); /* peer MSS caps the segment */
        CHECK(net_sock_send(b, hundred, 100) == 100);
        CHECK(net_sock_close(b) == 0);
    }

    /* ---- RST window (RFC 5961): off-window ignored, in-window aborts ---- */
    {
        int b = t_synsent(8083, iss);
        struct net_tcp_conn *tb;
        CHECK(b >= 0);
        tb = net_sock_tcp(b);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8083, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, 0, 0, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 1);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8083, peer + 1u + TCP_RX_WINDOW + 100u, 0,
                    (uint8_t)TCP_RST, 0u, 0, 0, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 0);
        CHECK(tb->state == NET_TCP_ESTABLISHED); /* forged RST held off */
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8083, peer + 1u, 0,
                    (uint8_t)TCP_RST, 0u, 0, 0, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 0);
        CHECK(tb->state == NET_TCP_CLOSED);
        CHECK(net_sock_close(b) == 0);
    }

    /* ---- ack_cover_w: future rejected, partial advances, stale ignored ---- */
    {
        uint32_t una0, nxt0;
        CHECK(net_sock_send(a, hello, sizeof(hello)) == (int)sizeof(hello));
        t = net_sock_tcp(a);
        una0 = t->snd_una;
        nxt0 = t->snd_nxt;
        CHECK(net_sock_tcp_ack_cover_w(a, nxt0 + 5u, rip, 80, 999u, 0u, 0u) == -2);
        CHECK(t->snd_una == una0 && t->snd_wnd == 2048u); /* future: nothing learned */
        CHECK(net_sock_tcp_ack_cover_w(a, una0 + 2u, rip, 80, 1234u, 0u, 0u) == 0);
        CHECK(t->snd_una == una0 + 2u && t->snd_wnd == 1234u);
        CHECK(net_sock_tcp_ack_cover_w(a, una0 + 1u, rip, 80, 555u, 0u, 0u) == 0);
        CHECK(t->snd_una == una0 + 2u && t->snd_wnd == 1234u); /* stale: unchanged */
        CHECK(net_sock_tcp_ack_cover_w(a, nxt0, rip, 99, 111u, 0u, 0u) == 0);
        CHECK(t->snd_wnd == 1234u); /* wrong peer port: window unlearned */
        /* Send window: in-flight (nxt-una=3) + 5 > wnd 4 refuses. */
        t->snd_wnd = 4u;
        CHECK(net_sock_send(a, hello, sizeof(hello)) < 0);
        CHECK(t->snd_nxt == nxt0);
    }

    /* ---- FIN_WAIT: piggyback FIN refused, header-only FIN completes ---- */
    {
        int b = t_synsent(8084, iss);
        struct net_tcp_conn *tb;
        CHECK(b >= 0);
        tb = net_sock_tcp(b);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8084, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, 0, 0, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 1);
        tb->state = NET_TCP_FIN_WAIT; /* active close already sent its FIN */
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8084, peer + 1u, iss + 1u,
                    (uint8_t)(TCP_FIN | TCP_ACK), 2048u, 0, 0, (const uint8_t *)"ab", 2);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 0);
        CHECK(tb->state == NET_TCP_FIN_WAIT); /* payload FIN never completes close */
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8084, peer + 1u, iss + 1u,
                    (uint8_t)(TCP_FIN | TCP_ACK), 2048u, 0, 0, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 0);
        CHECK(tb->state == NET_TCP_TIME_WAIT);
        CHECK(net_sock_close(b) == 0);
    }

    /* ---- RX overlap trim: straddling retransmit queues only its suffix ---- */
    {
        int b = t_synsent(8085, iss);
        struct net_tcp_conn *tb;
        uint8_t buf[64];
        uint32_t sip2;
        uint16_t sport2;
        int trunc = -1, n;
        CHECK(b >= 0);
        tb = net_sock_tcp(b);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8085, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, 0, 0, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 1);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8085, peer + 1u, iss + 1u,
                    (uint8_t)(TCP_ACK | TCP_PSH), 2048u, 0, 0, hello, sizeof(hello));
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        CHECK(tb->rcv_nxt == peer + 1u + sizeof(hello));
        /* Straddle: 3 dup bytes + 2 new ("AB") starting 3 before rcv_nxt. */
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8085, peer + 1u + sizeof(hello) - 3u, iss + 1u,
                    (uint8_t)(TCP_ACK | TCP_PSH), 2048u, 0, 0, (const uint8_t *)"XYZAB", 5);
        CHECK(net_stack_rx(fr, flen) == NET_CLASS_TCP);
        CHECK(tb->rcv_nxt == peer + 1u + sizeof(hello) + 2u);
        /* Queue is slot-per-call: "hello" then the trimmed suffix "AB". */
        n = net_tcp_recv_from(8085, buf, sizeof(buf), &sip2, &sport2, &trunc);
        CHECK(n == (int)sizeof(hello));
        CHECK(memcmp(buf, "hello", sizeof(hello)) == 0);
        n = net_tcp_recv_from(8085, buf, sizeof(buf), &sip2, &sport2, &trunc);
        CHECK(n == 2);
        CHECK(memcmp(buf, "AB", 2) == 0);
        CHECK(net_tcp_recv_from(8085, buf, sizeof(buf), &sip2, &sport2, &trunc) == -(NET_ERR_EMPTY));
    }

    /* ---- RTT sample (RFC 6298), Karn, backoff, fast retransmit ---- */
    {
        int b;
        struct net_tcp_conn *tb;
        unsigned owner = 0;
        int waiter = 0;
        const uint64_t spacing = 20000000u; /* 2s at 10MHz tick */
        CHECK(net_sock_close(a) == 0);
        b = t_synsent(8086, iss);
        CHECK(b >= 0);
        tb = net_sock_tcp(b);
        flen = t_mk(fr, t_gwmac, rip, self, 80, 8086, peer, iss + 1u,
                    (uint8_t)(TCP_SYN | TCP_ACK), 2048u, 0, 0, 0, 0);
        CHECK(net_sock_tcp_input(b, fr, flen, rep, &replen) == 1);
        CHECK(net_sock_send(b, hello, sizeof(hello)) == (int)sizeof(hello));
        CHECK(net_sock_tcp_retry_arm(b, 100000, spacing) == 0);
        CHECK(tb->retry_deadline == 100000u + spacing); /* unsampled: caller spacing */
        /* Covering ACK after 3,000,000 ticks: first sample sets SRTT/RTTVAR/RTO. */
        CHECK(net_sock_tcp_ack_cover_w(b, iss + 1u + sizeof(hello), rip, 80, 2048u, 3100000u, spacing) == 1);
        CHECK(tb->srtt == 3000000u && tb->rttvar == 1500000u);
        CHECK(tb->rto == 9000000u); /* SRTT + 4*RTTVAR */
        /* Next segment arms against the measured RTO, not caller spacing. */
        CHECK(net_sock_send(b, hello, sizeof(hello)) == (int)sizeof(hello));
        CHECK(net_sock_tcp_retry_arm(b, 4000000, spacing) == 0);
        CHECK(tb->retry_deadline == 4000000u + 9000000u);
        /* Due poll resends once, backs RTO off x2, re-arms from resend time. */
        CHECK(net_sock_tcp_retry_poll_one(b, 13000000u, spacing, &owner, &waiter) == 1);
        CHECK(tb->retry_count == 1u && tb->rto == 18000000u);
        CHECK(tb->retry_deadline == 13000000u + 18000000u);
        /* Karn: ACK of a retransmitted segment must not sample. */
        CHECK(net_sock_tcp_ack_cover_w(b, tb->snd_nxt, rip, 80, 2048u, 32000000u, spacing) == 1);
        CHECK(tb->srtt == 3000000u && tb->rto == 18000000u);
        /* Fast retransmit: 3 dup ACKs make the segment due at once. */
        CHECK(net_sock_send(b, hello, sizeof(hello)) == (int)sizeof(hello));
        CHECK(net_sock_tcp_retry_arm(b, 40000000u, spacing) == 0);
        CHECK(tb->retry_deadline == 40000000u + 18000000u);
        {
            uint32_t una = tb->snd_una;
            CHECK(net_sock_tcp_ack_cover_w(b, una, rip, 80, 2048u, 41000000u, spacing) == 0);
            CHECK(net_sock_tcp_ack_cover_w(b, una, rip, 80, 2048u, 41100000u, spacing) == 0);
            CHECK(tb->retry_deadline == 40000000u + 18000000u); /* not yet due */
            CHECK(net_sock_tcp_ack_cover_w(b, una, rip, 80, 2048u, 41200000u, spacing) == 0);
            CHECK(tb->retry_deadline == 40000000u); /* seg_sent: due now */
        }
        CHECK(net_sock_tcp_retry_poll_one(b, 42000000u, spacing, &owner, &waiter) == 1);
        CHECK(tb->retry_count == 1u);
        CHECK(net_sock_close(b) == 0);
    }

    printf("PASS: test_net_tcp\n");
    return 0;
}
