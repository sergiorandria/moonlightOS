/* tests/test_net_integration.c - cross-layer net integration (host-only).
 *
 * Drives the REAL production functions in the same order the net service
 * loop (userspace/net/v2_main.c + v2_main_rx_udp.h / v2_main_rx_tcp.h)
 * drives them, with frame bytes standing in for the virtio-net driver
 * seam (the copy out of wire.rxf in v2_main_rx.h):
 *
 *   RX:  frame bytes -> net_stack_rx -> per-class dispatch replica
 *        (udp: net_port_unbound purge + waiter match + dequeue;
 *         tcp: net_sock_demux + net_sock_tcp_input_at / ack_cover)
 *        -> net_udp_recv_from / net_tcp_recv_from socket delivery.
 *   TX:  net_stack_udp_send (UDP S_SEND payload leg) and
 *        net_sock_tcp_syn / net_sock_send + net_sock_tcp_tx_for
 *        (TCP legs) -> emitted frame bytes verified field by field,
 *        checksums recomputed independently.
 *   Err: ARP miss, oversize, corrupt checksum, short frame, send
 *        before ESTABLISHED, stop-and-wait second send, unbound-port
 *        purge and waiter expiry-exactly-once.
 *
 * Deterministic: fixed addresses/seqs/ticks, no clock, no I/O. */
#include "../userspace/net/cksum.h"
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

/* Task 2: ARP table implementation (same single-TU pattern as sock.c/stack.c). */
#include "../userspace/net/arp_cache.c"

static const uint8_t t_peer_mac[6] = {0x52, 0x55, 0x0a, 0x00, 0x02, 0x02};
static const uint32_t t_peer_ip = 0x0A000202u; /* 10.0.2.2 (gateway/peer) */

/* Service purge predicate replica (v2_main_rx_udp.h net_port_unbound):
 * a queued datagram whose port has no bound socket is dropped. */
static int t_port_unbound(uint16_t dport)
{
    return net_sock_demux(dport) < 0;
}

static uint16_t t_drop_port;
static int t_drop_this(uint16_t dport)
{
    return dport == t_drop_port;
}

/* Inbound UDP frame (eth + IP/20 + UDP/8 + payload), valid checksums,
 * addressed to NET_IP_SELF. Returns total frame length. */
static unsigned t_mk_udp_in(uint8_t *f, uint32_t sip, uint16_t sport, uint16_t dport, const uint8_t *pay,
                            unsigned paylen)
{
    unsigned tot = 20u + 8u + paylen;
    unsigned i;
    uint16_t ck;
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        f[i] = NET_MAC_SELF[i];
        f[6 + i] = t_peer_mac[i];
    }
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[14] = 0x45u;
    f[15] = 0u;
    f[16] = (uint8_t)(tot >> 8);
    f[17] = (uint8_t)(tot & 0xFFu);
    f[18] = 0x12u;
    f[19] = 0x34u;
    f[20] = 0x40u;
    f[21] = 0u;
    f[22] = 64u;
    f[23] = IP_PROTO_UDP;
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
    f[38] = (uint8_t)((8u + paylen) >> 8);
    f[39] = (uint8_t)(8u + paylen);
    f[40] = 0u;
    f[41] = 0u;
    for (i = 0; i < paylen; i++) /* bound: 1472 */
        f[42 + i] = pay[i];
    ck = net_udp_checksum(sip, NET_IP_SELF, f + 34, 8u + paylen);
    if (ck == 0)
        ck = 0xFFFFu;
    f[40] = (uint8_t)(ck >> 8);
    f[41] = (uint8_t)(ck & 0xFFu);
    return 14u + tot;
}

/* Inbound TCP frame (eth + IP/20 + TCP/20 + payload), valid checksums,
 * addressed to NET_IP_SELF. Mirrors t3_mk_tcp in tests/test_net_stack.c.
 * Returns total frame length. */
static unsigned t_mk_tcp_in(uint8_t *f, uint32_t sip, uint16_t sport, uint16_t dport, uint32_t seq, uint32_t ack,
                            uint8_t flags, const uint8_t *pay, unsigned paylen)
{
    unsigned tot = 20u + 20u + paylen;
    unsigned i;
    uint16_t ck;
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        f[i] = NET_MAC_SELF[i];
        f[6 + i] = t_peer_mac[i];
    }
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[14] = 0x45u;
    f[15] = 0u;
    f[16] = (uint8_t)(tot >> 8);
    f[17] = (uint8_t)(tot & 0xFFu);
    f[18] = 0x12u;
    f[19] = 0x34u;
    f[20] = 0x40u;
    f[21] = 0u;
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
    f[49] = 0u;
    f[50] = 0u;
    f[51] = 0u;
    f[52] = 0u;
    f[53] = 0u;
    for (i = 0; i < paylen; i++) /* bound: 537 */
        f[54 + i] = pay[i];
    ck = net_tcp_checksum(sip, NET_IP_SELF, f + 34, 20u + paylen);
    f[50] = (uint8_t)(ck >> 8);
    f[51] = (uint8_t)(ck & 0xFFu);
    return 14u + tot;
}

static uint32_t t_rd32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint16_t t_rd16(const uint8_t *p)
{
    return (uint16_t)(((unsigned)p[0] << 8) | (unsigned)p[1]);
}

/* Recompute the TCP checksum with the field zeroed; must reproduce the
 * wire value (independent check of an emitted frame). */
static int t_tcp_ck_ok(const uint8_t *f, unsigned long flen)
{
    uint8_t seg[1514];
    unsigned long seglen;
    uint16_t wire;
    unsigned i;
    if (flen < 54u || flen > sizeof(seg))
        return 0;
    seglen = (unsigned long)(t_rd16(f + 16) - 20u);
    if (seglen + 34u != flen)
        return 0;
    for (i = 0; i < seglen; i++) /* bound: 1480 */
        seg[i] = f[34 + i];
    wire = t_rd16(seg + 16);
    seg[16] = 0;
    seg[17] = 0;
    return net_tcp_checksum(t_rd32(f + 26), t_rd32(f + 30), seg, seglen) == wire;
}

static int t_ip_ck_ok(const uint8_t *f)
{
    uint8_t hdr[20];
    unsigned i;
    for (i = 0; i < 20u; i++) /* bound: 20 */
        hdr[i] = f[14 + i];
    {
        uint16_t wire = t_rd16(hdr + 10);
        hdr[10] = 0;
        hdr[11] = 0;
        return net_ip_checksum(hdr, 20) == wire;
    }
}

int main(void)
{
    uint8_t f[1514];
    uint8_t buf[1600];
    uint8_t rep[1514];
    unsigned long flen = 0;

    /* ---- A: UDP RX (driver bytes) -> stack -> waiter/socket delivery ---- */
    {
        static const uint8_t pay[] = {'p', 'i', 'n', 'g', '-', '4', '2'};
        int sid;
        unsigned wowner = 0;
        uint32_t sip = 0;
        uint16_t sport = 0;
        int trunc = -1;
        int n;
        unsigned fl;
        CHECK(net_stack_init() == 0);
        sid = net_sock_open(NET_SOCK_UDP, 4001, 42);
        CHECK(sid >= 0);
        /* Ownership gate the S_* handlers check before any other work. */
        CHECK(net_sock_owned(sid, 42) == 1);
        CHECK(net_sock_owned(sid, 43) == 0);
        CHECK(net_sock_owned(sid + 1, 42) == 0);
        /* Arm the S_RECV waiter exactly as the S_RECV miss leg does. */
        CHECK(net_waiter_arm(sid, 42, 100, 50) == 0);
        /* Driver seam: wire bytes in, classification, N1 purge, wake. */
        fl = t_mk_udp_in(f, t_peer_ip, 7777, 4001, pay, sizeof(pay));
        CHECK(net_stack_rx(f, fl) == NET_CLASS_UDP);
        net_udp_drop_if(t_port_unbound);
        CHECK(net_waiter_match_kind(4001, NET_SOCK_UDP, &wowner) == sid);
        CHECK(wowner == 42u);
        n = net_udp_recv_from(4001, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == (int)sizeof(pay));
        CHECK(trunc == 0);
        CHECK(sip == t_peer_ip);
        CHECK(sport == 7777);
        CHECK(memcmp(buf, pay, sizeof(pay)) == 0);
        net_waiter_clear(sid);
        trunc = -1;
        CHECK(net_udp_recv_from(4001, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        CHECK(trunc == 0);
        /* Unbound port: stack queues, service purge drops, bound socket
         * sees nothing (cross-socket invisibility end to end). */
        fl = t_mk_udp_in(f, t_peer_ip, 7777, 4999, pay, sizeof(pay));
        CHECK(net_stack_rx(f, fl) == NET_CLASS_UDP);
        net_udp_drop_if(t_port_unbound);
        trunc = -1;
        CHECK(net_udp_recv_from(4001, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        CHECK(net_udp_recv(buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        /* Corrupt payload (bad UDP checksum) and short frame: DROP,
         * nothing delivered -- never an empty-recv success. */
        fl = t_mk_udp_in(f, t_peer_ip, 7777, 4001, pay, sizeof(pay));
        f[fl - 1] ^= 0xFFu;
        CHECK(net_stack_rx(f, fl) == NET_CLASS_DROP);
        CHECK(net_stack_rx(f, 10) == NET_CLASS_DROP);
        trunc = -1;
        CHECK(net_udp_recv_from(4001, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        /* Close leg mirror (S_CLOSE abort path): release + drop only
         * this socket's queued datagrams. */
        fl = t_mk_udp_in(f, t_peer_ip, 7777, 4001, pay, sizeof(pay));
        CHECK(net_stack_rx(f, fl) == NET_CLASS_UDP);
        t_drop_port = 4001;
        CHECK(net_sock_close(sid) == 0);
        net_udp_drop_if(t_drop_this);
        CHECK(net_sock_owned(sid, 42) == 0);
        trunc = -1;
        CHECK(net_udp_recv_from(4001, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
    }

    /* ---- B: UDP socket send -> TX frame bytes; ARP/oversize errors ---- */
    {
        static const uint8_t pay[] = {'d', 'n', 's', '-', 'q', 'u', 'e', 'r', 'y'};
        unsigned long ulen;
        CHECK(net_stack_init() == 0);
        CHECK(net_stack_udp_send(t_peer_ip, 53, 4001, pay, sizeof(pay), f, &flen) == 0);
        CHECK(flen == 14u + 20u + 8u + sizeof(pay));
        CHECK(f[12] == 0x08 && f[13] == 0x00);            /* IPv4 ethertype */
        CHECK(memcmp(f, NET_MAC_GW, 6) == 0);             /* next-hop MAC */
        CHECK(memcmp(f + 6, NET_MAC_SELF, 6) == 0);
        CHECK(f[23] == IP_PROTO_UDP);
        CHECK(t_rd32(f + 26) == NET_IP_SELF);
        CHECK(t_rd32(f + 30) == t_peer_ip);
        CHECK(t_rd16(f + 34) == 4001 && t_rd16(f + 36) == 53);
        ulen = (unsigned long)t_rd16(f + 38);
        CHECK(ulen == 8u + sizeof(pay));
        CHECK(memcmp(f + 42, pay, sizeof(pay)) == 0);
        CHECK(t_ip_ck_ok(f) == 1);
        {
            uint8_t seg[64];
            unsigned i;
            uint16_t wire = t_rd16(f + 40);
            CHECK(wire != 0); /* builder never emits zero checksum */
            for (i = 0; i < ulen; i++) /* bound: 17 */
                seg[i] = f[34 + i];
            seg[6] = 0;
            seg[7] = 0;
            CHECK(net_udp_checksum(NET_IP_SELF, t_peer_ip, seg, ulen) == wire);
        }
        /* Oversize payload: -2, no frame length produced. */
        {
            static uint8_t big[1473];
            unsigned long blen = 777u;
            memset(big, 0x41, sizeof(big));
            CHECK(net_stack_udp_send(t_peer_ip, 53, 4001, big, sizeof(big), f, &blen) == -2);
            CHECK(blen == 777u);
        }
        /* No next hop at all: -1 (service maps this to S_ERR, and the
         * RPC payload leg must not answer S_OK). */
        net_arp_invalidate(NET_IP_GW);
        flen = 777u;
        CHECK(net_stack_udp_send(0x0A000263u, 53, 4001, pay, sizeof(pay), f, &flen) == -1);
        CHECK(flen == 777u);
        CHECK(net_stack_init() == 0);
    }

    /* ---- C: TCP connect -> data both ways -> FIN close, cross-layer ---- */
    {
        static const uint8_t req[] = {'G', 'E', 'T', ' ', '/', ' ', 'H', 'T', 'T', 'P', '/', '1', '.', '0', '\r', '\n', '\r', '\n'};
        static const uint8_t resp[] = {'H', 'T', 'T', 'P', '/', '1', '.', '0', ' ', '2', '0', '0', ' ', 'O', 'K', '\r', '\n', '\r', '\n', 'b', 'o', 'd', 'y'};
        const uint32_t iss = 0x11111111u;
        const uint32_t peer = 0x22222222u;
        uint16_t lport = 49153;
        uint8_t syn[1514];
        uint8_t sa[1514];
        unsigned long synlen = 0;
        unsigned long replen = 0;
        unsigned long txlen = 0;
        const uint8_t *txp;
        uint32_t sip = 0;
        uint16_t sport = 0;
        int trunc = -1;
        int n;
        unsigned fl;
        unsigned i;
        int sid = net_sock_open(NET_SOCK_TCP, lport, 43);
        CHECK(sid >= 0);
        CHECK(net_sock_owned(sid, 43) == 1);
        /* Send before ESTABLISHED: refused, no frame parked. */
        CHECK(net_sock_send(sid, req, sizeof(req)) == -1);
        CHECK(net_sock_tcp_tx_for(sid, &txlen) == (const uint8_t *)0 || txlen == 0u);
        /* SYN leg (S_CONNECT server side): bytes on the wire. */
        CHECK(net_stack_init() == 0);
        CHECK(net_sock_tcp_syn(sid, NET_MAC_GW, t_peer_ip, 80, iss, syn, &synlen) == 0);
        CHECK(synlen == 58u);
        CHECK(syn[23] == IP_PROTO_TCP);
        CHECK(t_rd16(syn + 34) == lport && t_rd16(syn + 36) == 80);
        CHECK((syn[47] & (uint8_t)TCP_SYN) != 0);
        CHECK(t_tcp_ck_ok(syn, synlen) == 1);
        /* SYN-ACK in: stack classify, per-entry demux, seam handshake. */
        for (i = 0; i < 58u; i++) /* bound: 58 */
            sa[i] = syn[i];
        for (i = 0; i < 6u; i++) /* bound: 6 */
        {
            sa[i] = syn[6 + i];
            sa[6 + i] = syn[i];
        }
        for (i = 0; i < 4u; i++) /* bound: 4 */
        {
            uint8_t b = sa[26 + i];
            sa[26 + i] = sa[30 + i];
            sa[30 + i] = b;
        }
        sa[34] = 0u;
        sa[35] = 80u;
        sa[36] = (uint8_t)(lport >> 8);
        sa[37] = (uint8_t)lport;
        sa[47] = (uint8_t)(TCP_SYN | TCP_ACK);
        sa[38] = (uint8_t)(peer >> 24);
        sa[39] = (uint8_t)(peer >> 16);
        sa[40] = (uint8_t)(peer >> 8);
        sa[41] = (uint8_t)peer;
        sa[42] = (uint8_t)((iss + 1u) >> 24);
        sa[43] = (uint8_t)((iss + 1u) >> 16);
        sa[44] = (uint8_t)((iss + 1u) >> 8);
        sa[45] = (uint8_t)(iss + 1u);
        sa[24] = 0u;
        sa[25] = 0u;
        sa[50] = 0u;
        sa[51] = 0u;
        {
            uint16_t ck = net_ip_checksum(sa + 14, 20);
            sa[24] = (uint8_t)(ck >> 8);
            sa[25] = (uint8_t)(ck & 0xFFu);
            ck = net_tcp_checksum(t_peer_ip, NET_IP_SELF, sa + 34, 24);
            sa[50] = (uint8_t)(ck >> 8);
            sa[51] = (uint8_t)(ck & 0xFFu);
        }
        CHECK(net_stack_rx(sa, 58) == NET_CLASS_TCP);
        CHECK(net_sock_demux(lport) == sid);
        CHECK(net_sock_tcp_input_at(sid, sa, 58, rep, &replen, 1000) == 1);
        CHECK(replen == 54u);
        CHECK(rep[47] == (uint8_t)TCP_ACK);
        CHECK(t_rd32(rep + 38) == iss + 1u);
        CHECK(t_rd32(rep + 42) == peer + 1u);
        CHECK(t_tcp_ck_ok(rep, replen) == 1);
        {
            struct net_tcp_conn *tc = net_sock_tcp(sid);
            CHECK(tc != 0);
            CHECK(tc->state == NET_TCP_ESTABLISHED);
        }
        /* Oversize send (> MSS): refused before ESTABLISHED data. */
        {
            static uint8_t big[537];
            memset(big, 0x42, sizeof(big));
            CHECK(net_sock_send(sid, big, sizeof(big)) == -1);
        }
        /* Data send: parked TX frame is the wire bytes. */
        CHECK(net_sock_send(sid, req, sizeof(req)) == (int)sizeof(req));
        txp = net_sock_tcp_tx_for(sid, &txlen);
        CHECK(txp != 0);
        CHECK(txlen == 54u + sizeof(req));
        CHECK(txp[23] == IP_PROTO_TCP);
        CHECK(t_rd16(txp + 34) == lport && t_rd16(txp + 36) == 80);
        CHECK(t_rd32(txp + 38) == iss + 1u);                    /* seq */
        CHECK(t_rd32(txp + 42) == peer + 1u);                   /* ack */
        CHECK(t_rd16(txp + 16) == 20u + 20u + (unsigned)sizeof(req));
        CHECK(memcmp(txp + 54, req, sizeof(req)) == 0);
        CHECK(t_tcp_ck_ok(txp, txlen) == 1);
        /* Service TX pass arms the retry; stop-and-wait rejects a
         * second send until the covering ACK disarms (rx_tcp leg). */
        CHECK(net_sock_tcp_retry_arm(sid, 1000, 100000) == 0);
        CHECK(net_sock_send(sid, req, 1) == -1);
        CHECK(net_sock_tcp_ack_cover(sid, iss + 1u + (uint32_t)sizeof(req), t_peer_ip, 80) == 1);
        /* DATA in: stack queues the stream segment; parked ACK out;
         * socket delivery via the TCP carve. */
        fl = t_mk_tcp_in(f, t_peer_ip, 80, lport, peer + 1u, iss + 1u + (uint32_t)sizeof(req), (uint8_t)TCP_ACK, resp,
                         sizeof(resp));
        CHECK(net_stack_rx(f, fl) == NET_CLASS_TCP);
        {
            unsigned long alen = 0;
            const uint8_t *ackf = net_tcp_ack_tx_for(lport, &alen);
            CHECK(ackf != 0);
            CHECK(alen == 54u);
            CHECK(ackf[47] == (uint8_t)TCP_ACK);
            CHECK(t_tcp_ck_ok(ackf, alen) == 1);
            net_tcp_ack_clear_for(lport);
        }
        n = net_tcp_recv_from(lport, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == (int)sizeof(resp));
        CHECK(trunc == 0);
        CHECK(sip == t_peer_ip && sport == 80);
        CHECK(memcmp(buf, resp, sizeof(resp)) == 0);
        trunc = -1;
        CHECK(net_tcp_recv_from(lport, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        /* Corrupt TCP data: DROP at the stack, nothing delivered. */
        fl = t_mk_tcp_in(f, t_peer_ip, 80, lport, peer + 1u + (uint32_t)sizeof(resp), iss + 1u + (uint32_t)sizeof(req),
                         (uint8_t)(TCP_ACK | TCP_PSH), resp, sizeof(resp));
        f[fl - 1] ^= 0xFFu;
        CHECK(net_stack_rx(f, fl) == NET_CLASS_DROP);
        CHECK(net_tcp_recv_from(lport, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        /* Graceful close leg: FIN parked, state FIN_WAIT, then the
         * abort release path (S_CLOSE on a non-live entry) frees it. */
        CHECK(net_sock_fin_close(sid) == 0);
        {
            struct net_tcp_conn *tc = net_sock_tcp(sid);
            CHECK(tc != 0);
            CHECK(tc->state == NET_TCP_FIN_WAIT);
        }
        txp = net_sock_tcp_tx_for(sid, &txlen);
        CHECK(txp != 0 && txlen == 54u);
        CHECK((txp[47] & (uint8_t)TCP_FIN) != 0);
        CHECK((txp[47] & (uint8_t)TCP_ACK) != 0);
        CHECK(t_tcp_ck_ok(txp, txlen) == 1);
        CHECK(net_sock_close(sid) == 0);
        CHECK(net_sock_owned(sid, 43) == 0);
        CHECK(net_sock_demux(lport) < 0);
    }

    /* ---- D: waiter expiry exactly once (S_TIMEOUT single reply) ---- */
    {
        int sid = net_sock_open(NET_SOCK_UDP, 4002, 44);
        int esid;
        unsigned eowner = 0;
        CHECK(sid >= 0);
        CHECK(net_waiter_arm(sid, 44, 100, 50) == 0);
        CHECK(net_waiter_expire(149, &esid, &eowner) < 0);
        esid = net_waiter_expire(151, &esid, &eowner);
        CHECK(esid == sid);
        CHECK(eowner == 44u);
        /* Second sweep: already cleared, no double reply. */
        CHECK(net_waiter_expire(1000, &esid, &eowner) < 0);
        CHECK(net_sock_close(sid) == 0);
    }

    printf("PASS: test_net_integration\n");
    return 0;
}
