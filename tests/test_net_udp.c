/* tests/test_net_udp.c - UDP datagram path: parser, TX builder, RX queue,
 * port demux, waiter arm/match/expire, close/reuse.
 *
 * Links the REAL production single-TU stack (sock.c + stack.c, same shape
 * as tests/test_net_stack.c). Deterministic, no network, no clock: waiter
 * deadlines use fake ticks.
 *
 * Live-path note (v2_main fragments, not includable here): the net ELF
 * purges unbound-port datagrams after net_stack_rx (net_udp_drop_if with
 * net_sock_demux<0) and purges a closing socket's queued datagrams in the
 * S_CLOSE/S_ABORT RPC legs after net_sock_close. The replicas below mirror
 * those exact sequences so the host test pins the live contract. */
#include "../userspace/net/cksum.h"
#include "../userspace/net/sock.c"
#include "../userspace/net/stack.c"
#include "../userspace/net/stack.h"
#include <limits.h>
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

/* ARP table implementation (same single-TU pattern as test_net_stack.c). */
#include "../userspace/net/arp_cache.c"

/* Drop-predicate replicas (v2_main_io.h shapes): unbound-port purge and
 * single-port purge for the close sequence. */
static uint16_t t_drop_port;

static int t_unbound(uint16_t dport)
{
    return net_sock_demux(dport) < 0;
}

static int t_drop_eq(uint16_t dport)
{
    return dport == t_drop_port;
}

/* Build a wire UDP/IPv4 frame with valid IP checksum and a UDP checksum
 * per mode (0 = computed, 1 = zero/"none", 2 = corrupted). Returns the
 * total frame length (eth + ip + udp + payload). Caller buffer >= 1514. */
static unsigned t_mk_udp(uint8_t *f, uint32_t sip, uint32_t dip, uint16_t sport, uint16_t dport,
                         const uint8_t *pay, unsigned paylen, int ckmode)
{
    static const uint8_t peer_mac[6] = {0x52u, 0x54u, 0x00u, 0x12u, 0x34u, 0x57u};
    unsigned tot = 20u + 8u + paylen;
    unsigned i;
    uint16_t ck;
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        f[i] = NET_MAC_SELF[i];
        f[6u + i] = peer_mac[i];
    }
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[14] = 0x45u;
    f[15] = 0x00u;
    f[16] = (uint8_t)(tot >> 8);
    f[17] = (uint8_t)tot;
    f[18] = 0x12u;
    f[19] = 0x34u;
    f[20] = 0x40u;
    f[21] = 0x00u;
    f[22] = 64u;
    f[23] = IP_PROTO_UDP;
    f[24] = 0u;
    f[25] = 0u;
    f[26] = (uint8_t)(sip >> 24);
    f[27] = (uint8_t)(sip >> 16);
    f[28] = (uint8_t)(sip >> 8);
    f[29] = (uint8_t)sip;
    f[30] = (uint8_t)(dip >> 24);
    f[31] = (uint8_t)(dip >> 16);
    f[32] = (uint8_t)(dip >> 8);
    f[33] = (uint8_t)dip;
    ck = net_ip_checksum(f + 14, 20);
    f[24] = (uint8_t)(ck >> 8);
    f[25] = (uint8_t)ck;
    f[34] = (uint8_t)(sport >> 8);
    f[35] = (uint8_t)sport;
    f[36] = (uint8_t)(dport >> 8);
    f[37] = (uint8_t)dport;
    f[38] = (uint8_t)((8u + paylen) >> 8);
    f[39] = (uint8_t)(8u + paylen);
    f[40] = 0u;
    f[41] = 0u;
    for (i = 0; i < paylen; i++) /* bound: 1472 */
        f[42u + i] = pay ? pay[i] : 0u;
    if (ckmode == 0)
    {
        ck = net_udp_checksum(sip, dip, f + 34, 8u + paylen);
        /* Zero result encodes as 0xFFFF on the wire (RFC 768); the test
         * payloads here never fold to zero, kept for parity. */
        if (ck == 0)
            ck = 0xFFFFu;
        f[40] = (uint8_t)(ck >> 8);
        f[41] = (uint8_t)ck;
    }
    else if (ckmode == 2)
    {
        f[40] = 0x12u;
        f[41] = 0x34u; /* arbitrary wrong checksum (unless it collides) */
        if (net_udp_checksum(sip, dip, f + 34, 8u + paylen) == 0)
            f[41] ^= 0xFFu;
    }
    /* ckmode 1: field stays zero = "no checksum" (RFC 768, IPv4). */
    return 14u + tot;
}

int main(void)
{
    /* ---- UDP header parser: units ---- */
    {
        uint8_t f[1514];
        static const uint8_t pay[5] = {'h', 'e', 'l', 'l', 'o'};
        unsigned flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4000u, 5300u, pay, sizeof(pay), 0);
        CHECK(udp_hdr_ok(f, flen) == 1);
        CHECK(udp_dport(f, flen) == 5300u);
        CHECK(udp_hdr_ok(NULL, 0) == 0);
        CHECK(udp_dport(NULL, 0) == 0);
        CHECK(udp_hdr_ok(f, 0) == 0);
        CHECK(udp_hdr_ok(f, 20) == 0); /* shorter than eth+ip+udp */
        CHECK(udp_hdr_ok(f, flen - 1u) == 0);
        /* Wrong protocol: TCP is not UDP. */
        f[14 + 9] = IP_PROTO_TCP;
        CHECK(udp_hdr_ok(f, flen) == 0);
        f[14 + 9] = IP_PROTO_UDP;
        /* Length bounds: ulen < header, ulen == 0. */
        f[38] = 0u;
        f[39] = 7u;
        CHECK(udp_hdr_ok(f, flen) == 0);
        f[39] = 0u;
        CHECK(udp_hdr_ok(f, flen) == 0);
        /* ulen beyond the IP total length but inside a padded frame:
         * the bound is ihl+ulen <= tot, NOT <= frame length. */
        {
            unsigned tot = 20u + 8u + sizeof(pay);
            memset(f, 0, sizeof(f));
            flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4000u, 5300u, pay, sizeof(pay), 0);
            f[38] = (uint8_t)((tot - 20u + 16u) >> 8); /* ulen = payload+hdr+16 */
            f[39] = (uint8_t)(tot - 20u + 16u);
            /* Frame buffer is padded well past the claimed ulen. */
            CHECK(udp_hdr_ok(f, flen + 64u) == 0);
            CHECK(net_classify(f, flen + 64u) == NET_CLASS_DROP);
        }
        /* Destination port 0 is reserved: never a valid demux target. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4000u, 0u, pay, sizeof(pay), 0);
        CHECK(udp_hdr_ok(f, flen) == 0);
        /* Fragmented datagrams (MF set, or nonzero fragment offset) are
         * dropped: this stack has no reassembly, so a fragment must never
         * be delivered as a standalone datagram. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4000u, 5300u, pay, sizeof(pay), 0);
        {
            uint16_t ck;
            f[14 + 6] = 0x20u; /* MF=1, offset=0 (first fragment) */
            f[14 + 7] = 0x00u;
            f[24] = 0u;
            f[25] = 0u;
            ck = net_ip_checksum(f + 14, 20);
            f[24] = (uint8_t)(ck >> 8);
            f[25] = (uint8_t)ck;
            CHECK(udp_hdr_ok(f, flen) == 0);
            f[14 + 6] = 0x20u; /* MF=1, offset=1 (later fragment) */
            f[14 + 7] = 0x01u;
            f[24] = 0u;
            f[25] = 0u;
            ck = net_ip_checksum(f + 14, 20);
            f[24] = (uint8_t)(ck >> 8);
            f[25] = (uint8_t)ck;
            CHECK(udp_hdr_ok(f, flen) == 0);
        }
    }
    /* ---- TX builder: exact wire bytes, checksum fold, route errors ---- */
    {
        static const uint8_t hello[13] = {0x48, 0x65, 0x6C, 0x6C, 0x6F, 0x2C, 0x20,
                                          0x77, 0x6F, 0x72, 0x6C, 0x64, 0x21};
        static const uint8_t expect[55] = {0x52, 0x55, 0x0a, 0x00, 0x02, 0x02, 0x52, 0x54, 0x00, 0x12, 0x34,
                                           0x56, 0x08, 0x00, 0x45, 0x00, 0x00, 0x29, 0x12, 0x34, 0x40, 0x00,
                                           0x40, 0x11, 0x10, 0x80, 0x0A, 0x00, 0x02, 0x0F, 0x0A, 0x00, 0x02,
                                           0x02, 0xC0, 0x00, 0x00, 0x35, 0x00, 0x15, 0xE6, 0x31, 0x48, 0x65,
                                           0x6C, 0x6C, 0x6F, 0x2C, 0x20, 0x77, 0x6F, 0x72, 0x6C, 0x64, 0x21};
        static uint8_t frame[1514];
        unsigned long flen = 0;
        net_stack_init();
        net_arp_init();
        CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, hello, sizeof(hello), frame, &flen) == 0);
        CHECK(flen == sizeof(expect));
        CHECK(memcmp(frame, expect, sizeof(expect)) == 0);
        /* Receiver fold over the produced segment (incl. checksum) is 0. */
        CHECK(net_udp_checksum((uint32_t)NET_IP_SELF, 0x0A000202u, frame + 34, 21u) == 0);
        CHECK(net_ip_checksum(frame + 14, 20) == 0);
        /* Pseudo-header unit vectors (odd/even segment lengths). */
        {
            static const uint8_t seg21[21] = {0x12, 0x34, 0x00, 0x35, 0x00, 0x15, 0x00, 0x00, 0x48, 0x65, 0x6C,
                                              0x6C, 0x6F, 0x2C, 0x20, 0x77, 0x6F, 0x72, 0x6C, 0x64, 0x21};
            static const uint8_t seg12[12] = {0x12, 0x34, 0x00, 0x35, 0x00, 0x0C, 0x00, 0x00, 0x74, 0x65, 0x73, 0x74};
            CHECK(net_udp_checksum(0x0A00020Fu, 0x0A000202u, seg21, sizeof(seg21)) == 0x93FEu);
            CHECK(net_udp_checksum(0x0A00020Fu, 0x0A000202u, seg12, sizeof(seg12)) == 0xED82u);
        }
        /* Empty datagram TX: NULL payload with len 0 is valid. */
        flen = 0;
        CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, NULL, 0, frame, &flen) == 0);
        CHECK(flen == 42u);
        CHECK(frame[38] == 0u && frame[39] == 8u);
        CHECK(net_udp_checksum((uint32_t)NET_IP_SELF, 0x0A000202u, frame + 34, 8u) == 0);
        /* Invalid arguments: -2, frame untouched. */
        memset(frame, 0xA5, sizeof(frame));
        CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, hello, sizeof(hello), NULL, &flen) == -2);
        CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, hello, sizeof(hello), frame, NULL) == -2);
        CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, NULL, 3, frame, &flen) == -2);
        CHECK(net_stack_udp_send(0x0A000202u, 0u, 49152u, hello, sizeof(hello), frame, &flen) == -2);
        CHECK(net_stack_udp_send(0u, 53u, 49152u, hello, sizeof(hello), frame, &flen) == -2);
        CHECK(frame[0] == 0xA5u && frame[41] == 0xA5u && frame[100] == 0xA5u);
        /* Oversize, incl. the wrap-around lengths that must be rejected
         * before any total-length arithmetic can wrap. */
        {
            static uint8_t bigpay[1473];
            memset(bigpay, 0x41, sizeof(bigpay));
            CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, bigpay, sizeof(bigpay), frame, &flen) == -2);
            CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, bigpay, ULONG_MAX, frame, &flen) == -2);
            CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, bigpay, ULONG_MAX - 41ul, frame, &flen) == -2);
            CHECK(frame[0] == 0xA5u && frame[100] == 0xA5u);
            /* Max legal payload: 1472 bytes -> 1514-byte frame. */
            CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, bigpay, 1472, frame, &flen) == 0);
            CHECK(flen == 1514u);
            CHECK(frame[38] == 0x05u && frame[39] == 0xC8u); /* ulen 1480 */
            CHECK(net_udp_checksum((uint32_t)NET_IP_SELF, 0x0A000202u, frame + 34, 1480u) == 0);
        }
        /* No route at all (gateway invalidated, off-link peer): -1. */
        net_arp_invalidate(NET_IP_GW);
        CHECK(net_stack_udp_send(0x0A000263u, 53u, 49152u, hello, sizeof(hello), frame, &flen) == -1);
        net_arp_init();
        /* Zero-result checksum encodes as 0xFFFF (RFC 768), never 0x0000.
         * Brute-force a 4-byte payload whose folded checksum is exactly 0
         * (bounded 65536 tries, deterministic), then send it for real. */
        {
            uint8_t seg[12];
            unsigned v;
            int found = 0;
            seg[0] = 0xC0u;
            seg[1] = 0x00u;
            seg[2] = 0x00u;
            seg[3] = 0x35u;
            seg[4] = 0x00u;
            seg[5] = 12u;
            seg[6] = 0u;
            seg[7] = 0u;
            seg[10] = 0u;
            seg[11] = 0u;
            for (v = 0; v < 65536u; v++)
            {
                seg[8] = (uint8_t)(v >> 8);
                seg[9] = (uint8_t)v;
                if (net_udp_checksum((uint32_t)NET_IP_SELF, 0x0A000202u, seg, sizeof(seg)) == 0)
                {
                    found = 1;
                    break;
                }
            }
            CHECK(found);
            flen = 0;
            CHECK(net_stack_udp_send(0x0A000202u, 53u, 49152u, seg + 8, 4, frame, &flen) == 0);
            CHECK(frame[40] == 0xFFu && frame[41] == 0xFFu);
            CHECK(net_udp_checksum((uint32_t)NET_IP_SELF, 0x0A000202u, frame + 34, 12u) == 0);
        }
    }
    /* ---- RX validation + delivery through the queue ---- */
    {
        static uint8_t f[1514];
        static uint8_t pad[1514 + 64];
        uint8_t buf[1600];
        static const uint8_t pay[13] = {'H', 'e', 'l', 'l', 'o', ',', ' ', 'w', 'o', 'r', 'l', 'd', '!'};
        uint32_t sip = 0;
        uint16_t sport = 0;
        int trunc = -1;
        int n;
        unsigned flen;
        net_stack_init();
        net_arp_init();
        /* Valid datagram addressed to us: delivered with source info. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        sip = 0;
        sport = 0;
        n = net_udp_recv_from(5300u, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == (int)sizeof(pay));
        CHECK(trunc == 0);
        CHECK(sip == 0x0A00020Fu && sport == 4001u);
        CHECK(memcmp(buf, pay, sizeof(pay)) == 0);
        /* Bad UDP checksum: dropped, nothing queued. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 2);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP);
        CHECK(net_udp_recv_from(5300u, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        /* Zero UDP checksum ("none", RFC 768 IPv4): accepted. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 1);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        n = net_udp_recv_from(5300u, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == (int)sizeof(pay) && memcmp(buf, pay, sizeof(pay)) == 0);
        /* Bad IP header checksum: dropped. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 0);
        f[24] ^= 0xFFu;
        CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP);
        CHECK(net_udp_recv_from(5300u, buf, sizeof(buf), 0, 0, 0) == -(NET_ERR_EMPTY));
        /* Malformed lengths: ulen < 8; ulen beyond IP total (even with a
         * padded frame buffer); frame shorter than IP total. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 0);
        f[38] = 0u;
        f[39] = 7u;
        CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP);
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 0);
        memset(pad, 0, sizeof(pad));
        memcpy(pad, f, flen);
        pad[38] = 0u;
        pad[39] = 8u + (uint8_t)sizeof(pay) + 16u; /* ulen > tot-ihl */
        CHECK(net_stack_rx(pad, flen + 64u) == NET_CLASS_DROP);
        CHECK(net_stack_rx(f, flen - 1u) == NET_CLASS_DROP);
        CHECK(net_stack_rx(NULL, flen) == NET_CLASS_DROP);
        CHECK(net_stack_rx(f, 0) == NET_CLASS_DROP);
        /* Fragmented (MF set): dropped, never queued as a datagram. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 0);
        {
            uint16_t ck;
            f[14 + 6] = 0x20u;
            f[24] = 0u;
            f[25] = 0u;
            ck = net_ip_checksum(f + 14, 20);
            f[24] = (uint8_t)(ck >> 8);
            f[25] = (uint8_t)ck;
            CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP);
        }
        CHECK(net_udp_recv_from(5300u, buf, sizeof(buf), 0, 0, 0) == -(NET_ERR_EMPTY));
        /* Empty datagram RX: delivered as a zero-length read. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, NULL, 0, 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        sip = 0;
        sport = 0;
        n = net_udp_recv_from(5300u, buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == 0 && trunc == 0);
        CHECK(sip == 0x0A00020Fu && sport == 4001u);
        /* Empty datagram with NULL buffer: still a successful 0 read. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, NULL, 0, 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        CHECK(net_udp_recv_from(5300u, NULL, 0, 0, 0, &trunc) == 0);
        CHECK(trunc == 0);
        /* Max-size datagram: 1472-byte payload round trip. */
        {
            static uint8_t bigpay[1472];
            static uint8_t bigbuf[1472];
            unsigned i;
            for (i = 0; i < sizeof(bigpay); i++)
                bigpay[i] = (uint8_t)(i & 0xFFu);
            flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, bigpay, sizeof(bigpay), 0);
            CHECK(flen == 1514u);
            CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
            trunc = -1;
            n = net_udp_recv_from(5300u, bigbuf, sizeof(bigbuf), 0, 0, &trunc);
            CHECK(n == 1472 && trunc == 0);
            CHECK(memcmp(bigbuf, bigpay, sizeof(bigpay)) == 0);
        }
        /* Oversize frame length: dropped before parsing. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4001u, 5300u, pay, sizeof(pay), 0);
        memset(pad, 0, sizeof(pad));
        memcpy(pad, f, flen);
        CHECK(net_stack_rx(pad, 1515u) == NET_CLASS_DROP);
        CHECK(net_udp_recv_from(5300u, buf, sizeof(buf), 0, 0, 0) == -(NET_ERR_EMPTY));
    }
    /* ---- Truncation semantics: partial copy, remainder discarded ---- */
    {
        static uint8_t f[1514];
        uint8_t buf[32];
        static const uint8_t pay[13] = {'H', 'e', 'l', 'l', 'o', ',', ' ', 'w', 'o', 'r', 'l', 'd', '!'};
        uint32_t sip = 0;
        uint16_t sport = 0;
        int trunc = -1;
        unsigned flen;
        net_stack_init();
        net_arp_init();
        /* Small user buffer: first cap bytes copied, -TRUNC, datagram
         * consumed (no second read returns the remainder). */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4002u, 5310u, pay, sizeof(pay), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        sip = 0;
        sport = 0;
        CHECK(net_udp_recv_from(5310u, buf, 4, &sip, &sport, &trunc) == -(NET_ERR_TRUNC));
        CHECK(trunc == 1);
        CHECK(sip == 0x0A00020Fu && sport == 4002u);
        CHECK(memcmp(buf, pay, 4) == 0);
        trunc = -1;
        CHECK(net_udp_recv_from(5310u, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        CHECK(trunc == 0);
        /* cap == 0 with a non-empty datagram: TRUNC, consumed. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4002u, 5310u, pay, sizeof(pay), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        CHECK(net_udp_recv_from(5310u, buf, 0, &sip, &sport, &trunc) == -(NET_ERR_TRUNC));
        CHECK(trunc == 1);
        /* NULL buffer with sufficient cap: TRUNC, consumed, source set. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4002u, 5310u, pay, sizeof(pay), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        sip = 0;
        sport = 0;
        CHECK(net_udp_recv_from(5310u, NULL, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_TRUNC));
        CHECK(trunc == 1 && sip == 0x0A00020Fu && sport == 4002u);
        CHECK(net_udp_recv_from(5310u, buf, sizeof(buf), 0, 0, 0) == -(NET_ERR_EMPTY));
        /* Exact-fit buffer: success, trunc cleared. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4002u, 5310u, pay, sizeof(pay), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        CHECK(net_udp_recv_from(5310u, buf, sizeof(pay), 0, 0, &trunc) == (int)sizeof(pay));
        CHECK(trunc == 0 && memcmp(buf, pay, sizeof(pay)) == 0);
    }
    /* ---- Queue full: drop-newest, silent, no overwrite ---- */
    {
        static uint8_t f[1514];
        uint8_t buf[8];
        unsigned flen;
        unsigned i;
        int trunc = -1;
        net_stack_init();
        net_arp_init();
        for (i = 0; i < NET_UDP_QDEPTH; i++)
        {
            uint8_t p[1];
            p[0] = (uint8_t)('0' + i);
            flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4003u, 5320u, p, 1, 0);
            CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        }
        /* Fifth arrival: classified UDP, silently dropped (drop-newest). */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4003u, 5320u, (const uint8_t *)"9", 1, 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        for (i = 0; i < NET_UDP_QDEPTH; i++)
        {
            trunc = -1;
            CHECK(net_udp_recv_from(5320u, buf, sizeof(buf), 0, 0, &trunc) == 1);
            CHECK(buf[0] == (uint8_t)('0' + i)); /* FIFO order, no overwrite */
        }
        trunc = -1;
        CHECK(net_udp_recv_from(5320u, buf, sizeof(buf), 0, 0, &trunc) == -(NET_ERR_EMPTY));
        CHECK(trunc == 0);
    }
    /* ---- Middle removal: followers shift left, none duplicated/lost ---- */
    {
        static uint8_t f[1514];
        uint8_t buf[8];
        unsigned flen;
        int trunc = -1;
        net_stack_init();
        net_arp_init();
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4004u, 5325u, (const uint8_t *)"m1", 2, 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4005u, 5326u, (const uint8_t *)"mid", 3, 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4004u, 5325u, (const uint8_t *)"m2", 2, 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        /* Remove the middle element (port 5326); both 5325 datagrams must
         * survive in order, exactly once each. */
        trunc = -1;
        CHECK(net_udp_recv_from(5326u, buf, sizeof(buf), 0, 0, &trunc) == 3);
        CHECK(memcmp(buf, "mid", 3) == 0 && trunc == 0);
        trunc = -1;
        CHECK(net_udp_recv_from(5325u, buf, sizeof(buf), 0, 0, &trunc) == 2);
        CHECK(memcmp(buf, "m1", 2) == 0);
        trunc = -1;
        CHECK(net_udp_recv_from(5325u, buf, sizeof(buf), 0, 0, &trunc) == 2);
        CHECK(memcmp(buf, "m2", 2) == 0);
        trunc = -1;
        CHECK(net_udp_recv_from(5325u, buf, sizeof(buf), 0, 0, &trunc) == -(NET_ERR_EMPTY));
        CHECK(trunc == 0);
    }
    /* ---- Port demux, bind conflict, absent listener ---- */
    {
        static uint8_t f[1514];
        uint8_t buf[32];
        static const uint8_t pa[4] = {'A', 'A', 'A', 'A'};
        static const uint8_t pb[3] = {'B', 'B', 'B'};
        uint32_t sip = 0;
        uint16_t sport = 0;
        int trunc = -1;
        int sa, sb;
        unsigned flen;
        net_stack_init();
        net_arp_init();
        /* Bind conflict: duplicate port fails for same and other kind. */
        sa = net_sock_open(NET_SOCK_UDP, 5330u, 5);
        CHECK(sa >= 0);
        CHECK(net_sock_open(NET_SOCK_UDP, 5330u, 6) < 0);
        CHECK(net_sock_open(NET_SOCK_TCP, 5330u, 6) < 0);
        CHECK(net_sock_open(99u, 5331u, 5) < 0);
        CHECK(net_sock_demux(5330u) == sa);
        CHECK(net_sock_demux(5999u) < 0);
        sb = net_sock_open(NET_SOCK_UDP, 5331u, 5);
        CHECK(sb >= 0);
        /* Queue in A,B order; drain B first without touching A. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4010u, 5330u, pa, sizeof(pa), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4011u, 5331u, pb, sizeof(pb), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        CHECK(net_udp_recv_from(5331u, buf, sizeof(buf), &sip, &sport, &trunc) == (int)sizeof(pb));
        CHECK(sport == 4011u && memcmp(buf, pb, sizeof(pb)) == 0);
        trunc = -1;
        CHECK(net_udp_recv_from(5330u, buf, sizeof(buf), &sip, &sport, &trunc) == (int)sizeof(pa));
        CHECK(sport == 4010u && memcmp(buf, pa, sizeof(pa)) == 0);
        /* Absent listener: the stack queue accepts by port alone; the live
         * loop purges unbound ports (replica of v2_main_rx_udp) so the
         * datagram is never delivered to anyone. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4012u, 5999u, pa, sizeof(pa), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        net_udp_drop_if(t_unbound);
        trunc = -1;
        CHECK(net_udp_recv_from(5999u, buf, sizeof(buf), &sip, &sport, &trunc) == -(NET_ERR_EMPTY));
        CHECK(trunc == 0);
        CHECK(net_sock_close(sa) == 0);
        CHECK(net_sock_close(sb) == 0);
    }
    /* ---- Fair-share bound: 4 concurrent opens, 5th fails ---- */
    {
        int ids[4];
        unsigned i;
        net_stack_init();
        net_arp_init();
        for (i = 0; i < 4u; i++)
        {
            ids[i] = net_sock_open(NET_SOCK_UDP, (uint16_t)(5340u + i), 5);
            CHECK(ids[i] >= 0);
        }
        CHECK(net_sock_open(NET_SOCK_UDP, 5350u, 5) < 0);
        for (i = 0; i < 4u; i++)
            CHECK(net_sock_close(ids[i]) == 0);
    }
    /* ---- Waiter arm/match/expire + kind guard ---- */
    {
        int su, st;
        unsigned owner = 0;
        int rsock = -9;
        unsigned rowner = 0;
        net_stack_init();
        net_arp_init();
        su = net_sock_open(NET_SOCK_UDP, 5360u, 5);
        CHECK(su >= 0);
        st = net_sock_open(NET_SOCK_TCP, 5361u, 7);
        CHECK(st >= 0);
        /* Wrong owner / bad id cannot arm; timeout 0 arms nothing. */
        CHECK(net_waiter_arm(su, 6, 100, 50) < 0);
        CHECK(net_waiter_arm(-1, 5, 100, 50) < 0);
        CHECK(net_waiter_arm(99, 5, 100, 50) < 0);
        CHECK(net_waiter_arm(su, 5, 100, 0) == 1);
        CHECK(net_waiter_match_kind(5360u, (unsigned)NET_SOCK_UDP, &owner) < 0);
        /* Arm both kinds; kind-guarded match never cross-wakes. */
        CHECK(net_waiter_arm(su, 5, 100, 50) == 0);
        CHECK(net_waiter_arm(st, 7, 100, 50) == 0);
        owner = 0;
        CHECK(net_waiter_match_kind(5360u, (unsigned)NET_SOCK_UDP, &owner) == su);
        CHECK(owner == 5u);
        CHECK(net_waiter_match_kind(5360u, (unsigned)NET_SOCK_TCP, &owner) < 0);
        CHECK(net_waiter_match_kind(5361u, (unsigned)NET_SOCK_TCP, &owner) == st);
        CHECK(owner == 7u);
        CHECK(net_waiter_match_kind(5361u, 99u, &owner) < 0);
        CHECK(net_waiter_match_kind(5999u, (unsigned)NET_SOCK_UDP, &owner) < 0);
        /* Expiry boundary: deadline 150; 149 misses, 150 fires once. */
        CHECK(net_waiter_expire(149, &rsock, &rowner) < 0);
        {
            int first = net_waiter_expire(150, &rsock, &rowner);
            CHECK(first == su || first == st); /* slot order, either armed */
            CHECK((first == su && rowner == 5u) || (first == st && rowner == 7u));
            CHECK(net_waiter_expire(150, &rsock, &rowner) == (first == su ? st : su));
            CHECK(net_waiter_expire(200, &rsock, &rowner) < 0);
        }
        CHECK(net_sock_close(su) == 0);
        CHECK(net_sock_close(st) == 0);
    }
    /* ---- Close during armed wait + close/reuse (no stale delivery) ---- */
    {
        static uint8_t f[1514];
        uint8_t buf[32];
        static const uint8_t oldpay[3] = {'o', 'l', 'd'};
        static const uint8_t newpay[3] = {'n', 'e', 'w'};
        int s1, s2;
        unsigned owner = 0;
        unsigned flen;
        int trunc = -1;
        net_stack_init();
        net_arp_init();
        s1 = net_sock_open(NET_SOCK_UDP, 5370u, 5);
        CHECK(s1 >= 0);
        CHECK(net_waiter_arm(s1, 5, 100, 50) == 0);
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4020u, 5370u, oldpay, sizeof(oldpay), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        /* Close (live S_CLOSE sequence: capture port, close frees the
         * socket + waiter, drop_if purges only this port's queue). */
        t_drop_port = 5370u;
        CHECK(net_sock_close(s1) == 0);
        net_udp_drop_if(t_drop_eq);
        /* Post-close state: waiter gone (match + expire both miss),
         * demux/ownership closed, double close fails, arm fails. */
        CHECK(net_waiter_match_kind(5370u, (unsigned)NET_SOCK_UDP, &owner) < 0);
        CHECK(net_waiter_expire(1000, 0, 0) < 0);
        CHECK(net_sock_demux(5370u) < 0);
        CHECK(net_sock_owned(s1, 5) == 0);
        CHECK(net_sock_close(s1) < 0);
        CHECK(net_waiter_arm(s1, 5, 100, 50) < 0);
        trunc = -1;
        CHECK(net_udp_recv_from(5370u, buf, sizeof(buf), 0, 0, &trunc) == -(NET_ERR_EMPTY));
        /* Reuse: same port, new owner (slot may be recycled). The queued
         * pre-close datagram must not leak to the new owner. */
        s2 = net_sock_open(NET_SOCK_UDP, 5370u, 9);
        CHECK(s2 >= 0);
        CHECK(net_sock_demux(5370u) == s2);
        CHECK(net_sock_owned(s2, 9) != 0);
        CHECK(net_sock_owned(s2, 5) == 0);
        CHECK(net_waiter_arm(s2, 5, 100, 50) < 0); /* stale owner cannot arm */
        CHECK(net_waiter_arm(s2, 9, 100, 50) == 0);
        owner = 0;
        CHECK(net_waiter_match_kind(5370u, (unsigned)NET_SOCK_UDP, &owner) == s2);
        CHECK(owner == 9u);
        net_waiter_clear(s2);
        trunc = -1;
        CHECK(net_udp_recv_from(5370u, buf, sizeof(buf), 0, 0, &trunc) == -(NET_ERR_EMPTY));
        /* Fresh traffic after reuse is delivered normally. */
        flen = t_mk_udp(f, 0x0A00020Fu, (uint32_t)NET_IP_SELF, 4021u, 5370u, newpay, sizeof(newpay), 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        CHECK(net_udp_recv_from(5370u, buf, sizeof(buf), 0, 0, &trunc) == (int)sizeof(newpay));
        CHECK(memcmp(buf, newpay, sizeof(newpay)) == 0);
        CHECK(net_sock_close(s2) == 0);
        /* Close with an armed waiter and no traffic: expiry must not fire
         * for the closed socket afterwards. */
        s1 = net_sock_open(NET_SOCK_UDP, 5371u, 5);
        CHECK(s1 >= 0);
        CHECK(net_waiter_arm(s1, 5, 100, 50) == 0);
        CHECK(net_sock_close(s1) == 0);
        CHECK(net_waiter_expire(1000, 0, 0) < 0);
        CHECK(net_waiter_match_kind(5371u, (unsigned)NET_SOCK_UDP, &owner) < 0);
    }
    printf("test_net_udp: OK\n");
    return 0;
}
