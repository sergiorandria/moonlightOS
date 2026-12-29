/* tests/test_net_ip.c - Ethernet / IPv4 / ARP / ICMP-echo RX contracts.
 *
 * Single-TU pattern mirrors tests/test_net_stack.c: the real production
 * sock.c/stack.c/arp_cache.c translation units are included, so every
 * vector below exercises shipping code, never a replica parser. The
 * builders here are fixtures only; checksums come from production
 * cksum.h helpers. Deterministic, no network, no clock (ARP ticks are
 * fed explicitly). */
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
        {                                                                                                                \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

#include "../userspace/net/arp_cache.c"

#define T_PEER_IP 0x0A000202u /* 10.0.2.2 */
#define T_GW_IP 0x0A000202u

static const uint8_t t_peer_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x03};
static const uint8_t t_bcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const uint8_t t_zero_mac[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static void t_fix_ip(uint8_t *f, unsigned ihl_bytes)
{
    uint16_t ck;
    f[ETH_HDR_LEN + 10] = 0u;
    f[ETH_HDR_LEN + 11] = 0u;
    ck = net_ip_checksum(f + ETH_HDR_LEN, ihl_bytes);
    f[ETH_HDR_LEN + 10] = (uint8_t)(ck >> 8);
    f[ETH_HDR_LEN + 11] = (uint8_t)(ck & 0xFFu);
}

static void t_fix_udp(uint8_t *f, unsigned ihl_bytes, uint32_t sip, uint32_t dip, unsigned ulen)
{
    unsigned off = ETH_HDR_LEN + ihl_bytes;
    uint16_t ck;
    f[off + 6] = 0u;
    f[off + 7] = 0u;
    ck = net_udp_checksum(sip, dip, f + off, ulen);
    if (ck == 0u)
        ck = 0xFFFFu; /* RFC 768: wire zero means "no checksum" */
    f[off + 6] = (uint8_t)(ck >> 8);
    f[off + 7] = (uint8_t)(ck & 0xFFu);
}

/* Peer -> (sip:dip) UDP frame. ihl_bytes is 20 (no options) or 24 (4 option
 * bytes). Returns wire length (no Ethernet padding). */
static unsigned t_mk_udp(uint8_t *f, uint32_t sip, uint32_t dip, uint16_t sport, uint16_t dport,
                         const uint8_t *pay, unsigned paylen, unsigned ihl_bytes, uint8_t ttl, uint16_t frag)
{
    unsigned tot = ihl_bytes + UDP_HDR_LEN + paylen;
    unsigned off = ETH_HDR_LEN + ihl_bytes;
    unsigned i;
    memset(f, 0, ETH_HDR_LEN + tot);
    for (i = 0; i < 6u; i++)
    {
        f[i] = NET_MAC_SELF[i];
        f[ETH_ADDR_LEN + i] = t_peer_mac[i];
    }
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[ETH_HDR_LEN] = (uint8_t)(0x40u | (ihl_bytes / 4u));
    f[ETH_HDR_LEN + 1] = 0u;
    f[ETH_HDR_LEN + 2] = (uint8_t)(tot >> 8);
    f[ETH_HDR_LEN + 3] = (uint8_t)(tot & 0xFFu);
    f[ETH_HDR_LEN + 4] = 0x12u;
    f[ETH_HDR_LEN + 5] = 0x34u;
    f[ETH_HDR_LEN + 6] = (uint8_t)(frag >> 8);
    f[ETH_HDR_LEN + 7] = (uint8_t)(frag & 0xFFu);
    f[ETH_HDR_LEN + 8] = ttl;
    f[ETH_HDR_LEN + 9] = (uint8_t)IP_PROTO_UDP;
    f[ETH_HDR_LEN + 12] = (uint8_t)(sip >> 24);
    f[ETH_HDR_LEN + 13] = (uint8_t)(sip >> 16);
    f[ETH_HDR_LEN + 14] = (uint8_t)(sip >> 8);
    f[ETH_HDR_LEN + 15] = (uint8_t)sip;
    f[ETH_HDR_LEN + 16] = (uint8_t)(dip >> 24);
    f[ETH_HDR_LEN + 17] = (uint8_t)(dip >> 16);
    f[ETH_HDR_LEN + 18] = (uint8_t)(dip >> 8);
    f[ETH_HDR_LEN + 19] = (uint8_t)dip;
    for (i = IP_MIN; i < ihl_bytes; i++)
        f[ETH_HDR_LEN + i] = 0x01u; /* NOP options */
    f[off] = (uint8_t)(sport >> 8);
    f[off + 1] = (uint8_t)sport;
    f[off + 2] = (uint8_t)(dport >> 8);
    f[off + 3] = (uint8_t)dport;
    f[off + 4] = (uint8_t)((UDP_HDR_LEN + paylen) >> 8);
    f[off + 5] = (uint8_t)(UDP_HDR_LEN + paylen);
    for (i = 0; i < paylen; i++)
        f[off + UDP_HDR_LEN + i] = pay[i];
    t_fix_ip(f, ihl_bytes);
    t_fix_udp(f, ihl_bytes, sip, dip, UDP_HDR_LEN + paylen);
    return ETH_HDR_LEN + tot;
}

/* Peer -> dip ICMP echo frame (ihl 20). Returns wire length. */
static unsigned t_mk_icmp(uint8_t *f, uint32_t sip, uint32_t dip, uint8_t type, uint16_t id, uint16_t seq,
                          const uint8_t *pay, unsigned paylen, uint8_t ttl)
{
    unsigned i;
    uint16_t ck;
    memset(f, 0, 14u + 20u + 8u + paylen);
    for (i = 0; i < 6u; i++)
    {
        f[i] = NET_MAC_SELF[i];
        f[ETH_ADDR_LEN + i] = t_peer_mac[i];
    }
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[14] = 0x45u;
    f[16] = 0u;
    f[17] = (uint8_t)(20u + 8u + paylen);
    f[18] = 0x12u;
    f[19] = 0x34u;
    f[20] = 0x40u;
    f[21] = 0x00u;
    f[22] = ttl;
    f[23] = (uint8_t)IP_PROTO_ICMP;
    f[26] = (uint8_t)(sip >> 24);
    f[27] = (uint8_t)(sip >> 16);
    f[28] = (uint8_t)(sip >> 8);
    f[29] = (uint8_t)sip;
    f[30] = (uint8_t)(dip >> 24);
    f[31] = (uint8_t)(dip >> 16);
    f[32] = (uint8_t)(dip >> 8);
    f[33] = (uint8_t)dip;
    t_fix_ip(f, 20u);
    f[34] = type;
    f[35] = 0u;
    f[38] = (uint8_t)(id >> 8);
    f[39] = (uint8_t)id;
    f[40] = (uint8_t)(seq >> 8);
    f[41] = (uint8_t)seq;
    for (i = 0; i < paylen; i++)
        f[42 + i] = pay[i];
    ck = net_icmp_checksum(f + 34, 8u + paylen);
    f[36] = (uint8_t)(ck >> 8);
    f[37] = (uint8_t)(ck & 0xFFu);
    return 14u + 20u + 8u + paylen;
}

static void t_mk_arp(uint8_t *f, const uint8_t *dmac, const uint8_t *emac, unsigned op, const uint8_t *sha,
                     uint32_t spa, const uint8_t *tha, uint32_t tpa)
{
    unsigned i;
    memset(f, 0, NET_ARP_FRAME_LEN);
    for (i = 0; i < 6u; i++)
    {
        f[i] = dmac[i];
        f[ETH_ADDR_LEN + i] = emac[i];
        f[22 + i] = sha[i];
        f[32 + i] = tha[i];
    }
    f[12] = 0x08u;
    f[13] = 0x06u;
    f[14] = 0x00u;
    f[15] = 0x01u;
    f[16] = 0x08u;
    f[17] = 0x00u;
    f[18] = 6u;
    f[19] = 4u;
    f[20] = 0x00u;
    f[21] = (uint8_t)op;
    f[28] = (uint8_t)(spa >> 24);
    f[29] = (uint8_t)(spa >> 16);
    f[30] = (uint8_t)(spa >> 8);
    f[31] = (uint8_t)spa;
    f[38] = (uint8_t)(tpa >> 24);
    f[39] = (uint8_t)(tpa >> 16);
    f[40] = (uint8_t)(tpa >> 8);
    f[41] = (uint8_t)tpa;
}

static int t_udp_empty(void)
{
    uint8_t b[8];
    uint32_t sip = 0;
    uint16_t sport = 0;
    int trunc = -1;
    return net_udp_recv(b, sizeof(b), &sip, &sport, &trunc) == -(NET_ERR_EMPTY) && trunc == 0;
}

int main(void)
{
    static const uint8_t hello[13] = {0x48, 0x65, 0x6C, 0x6C, 0x6F, 0x2C, 0x20, 0x77, 0x6F, 0x72, 0x6C, 0x64, 0x21};
    static uint8_t f[1518];
    uint8_t buf[1472];
    uint8_t mac[6];
    uint32_t sip = 0, rip = 0;
    uint16_t sport = 0;
    int trunc = -1;
    int n;
    unsigned flen, i;

    /* ---- Valid IPv4/UDP byte-level contract (RFC 791, RFC 768) ---- */
    CHECK(net_stack_init() == 0);
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, sizeof(hello), 20u, 64u, 0x4000u);
    CHECK(flen == 55u);
    CHECK(f[12] == 0x08u && f[13] == 0x00u);
    CHECK(f[14] == 0x45u && f[15] == 0x00u);
    CHECK(f[16] == 0x00u && f[17] == 41u); /* tot = 20+8+13 */
    CHECK(f[20] == 0x40u && f[21] == 0x00u); /* DF */
    CHECK(f[22] == 64u && f[23] == IP_PROTO_UDP);
    CHECK(net_ip_checksum(f + ETH_HDR_LEN, 20u) == 0u);
    CHECK(net_udp_checksum(T_PEER_IP, (uint32_t)NET_IP_SELF, f + 34, 21u) == 0u);
    CHECK(ip_hdr_ok(f, flen) == 1);
    CHECK(ip_rx_ok(f, flen) == 1);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
    trunc = -1;
    n = net_udp_recv(buf, sizeof(buf), &sip, &sport, &trunc);
    CHECK(n == 13 && trunc == 0 && sip == T_PEER_IP && sport == 49152);
    CHECK(memcmp(buf, hello, sizeof(hello)) == 0);
    CHECK(t_udp_empty());

    /* Ethernet padding beyond IP total length is ignored, never payload. */
    memset(f + flen, 0xEE, 60u - flen);
    CHECK(net_stack_rx(f, 60u) == NET_CLASS_UDP);
    trunc = -1;
    n = net_udp_recv(buf, sizeof(buf), &sip, &sport, &trunc);
    CHECK(n == 13 && trunc == 0);
    CHECK(memcmp(buf, hello, sizeof(hello)) == 0);

    /* Options: IHL 24 accepted and skipped (ignore rule), payload still exact. */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 4000, 53, hello, 5u, 24u, 64u, 0x4000u);
    CHECK(f[14] == 0x46u);
    CHECK(ip_rx_ok(f, flen) == 1);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
    trunc = -1;
    n = net_udp_recv(buf, sizeof(buf), &sip, &sport, &trunc);
    CHECK(n == 5 && memcmp(buf, hello, 5) == 0);

    /* Empty UDP payload is a valid datagram. */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 4001, 53, hello, 0u, 20u, 64u, 0x4000u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
    trunc = -1;
    CHECK(net_udp_recv(buf, sizeof(buf), &sip, &sport, &trunc) == 0 && trunc == 0);

    /* Maximum UDP payload for the 1500-byte IP MTU: 1472 bytes, 1514 frame. */
    {
        static uint8_t big[1472];
        for (i = 0; i < sizeof(big); i++)
            big[i] = (uint8_t)i;
        flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 4002, 53, big, sizeof(big), 20u, 64u, 0x4000u);
        CHECK(flen == ETH_FRAME_MAX);
        CHECK(f[16] == 0x05u && f[17] == 0xDCu); /* tot = 1500 */
        CHECK(net_stack_rx(f, flen) == NET_CLASS_UDP);
        trunc = -1;
        n = net_udp_recv(buf, sizeof(buf), &sip, &sport, &trunc);
        CHECK(n == 1472 && trunc == 0);
        CHECK(buf[0] == 0u && buf[1] == 1u && buf[1471] == (uint8_t)1471);
        /* One byte over the frame maximum: dropped before any parse. */
        CHECK(net_stack_rx(f, (unsigned long)ETH_FRAME_MAX + 1u) == NET_CLASS_DROP);
        CHECK(t_udp_empty());
    }

    /* ---- Incoherent lengths (RFC 791 total length is authoritative) ---- */
    /* tot < IHL */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    f[17] = 19u;
    t_fix_ip(f, 20u);
    CHECK(ip_hdr_ok(f, flen) == 0 && ip_rx_ok(f, flen) == 0);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* tot beyond buffer */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    f[16] = 0u;
    f[17] = 100u;
    t_fix_ip(f, 20u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* tot beyond the 1500 MTU even when the buffer is larger */
    memset(f, 0, sizeof(f));
    f[12] = 0x08u;
    f[13] = 0x00u;
    f[14] = 0x45u;
    f[16] = (uint8_t)(1501u >> 8);
    f[17] = (uint8_t)(1501u & 0xFFu);
    f[20] = 0x40u;
    f[22] = 64u;
    f[23] = (uint8_t)IP_PROTO_UDP;
    t_fix_ip(f, 20u);
    CHECK(ip_hdr_ok(f, 1515u) == 0 && ip_rx_ok(f, 1515u) == 0);
    /* Version 6 in an IPv4 ethertype frame */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    f[14] = 0x65u;
    t_fix_ip(f, 20u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* IHL below minimum */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    f[14] = 0x44u;
    t_fix_ip(f, 16u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* IHL 24 but the buffer ends inside the options */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 24u, 64u, 0x4000u);
    CHECK(net_stack_rx(f, ETH_HDR_LEN + 20u) == NET_CLASS_DROP && t_udp_empty());
    /* Truncated Ethernet header / empty frame */
    CHECK(net_stack_rx(f, ETH_HDR_LEN - 1u) == NET_CLASS_DROP);
    CHECK(net_stack_rx(f, 0u) == NET_CLASS_DROP);
    CHECK(net_stack_rx(0, flen) == NET_CLASS_DROP);
    /* UDP length below header size */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    f[39] = 7u;
    t_fix_udp(f, 20u, T_PEER_IP, (uint32_t)NET_IP_SELF, 13u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* UDP length extends past IP total length into Ethernet padding */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 4u, 20u, 64u, 0x4000u);
    memset(f + flen, 0, 60u - flen);
    f[38] = 0u;
    f[39] = 16u; /* ulen 16 > tot-ihl = 12 */
    t_fix_udp(f, 20u, T_PEER_IP, (uint32_t)NET_IP_SELF, 16u);
    CHECK(ip_rx_ok(f, 60u) == 1); /* IP layer itself is coherent */
    CHECK(net_stack_rx(f, 60u) == NET_CLASS_DROP && t_udp_empty());

    /* ---- Bad header fields: checksum, TTL, fragmentation, addresses ---- */
    /* Corrupt IP checksum (UDP path drops; pre-fix TTL/frag/addr cases below
     * were accepted and queued). */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    f[15] ^= 0x01u;
    CHECK(ip_rx_ok(f, flen) == 0);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* TTL 0: shape-valid (ip_hdr_ok) but refused at the RX gate. */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 0u, 0x4000u);
    CHECK(ip_hdr_ok(f, flen) == 1 && ip_rx_ok(f, flen) == 0);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* MF set: fragment refused (no reassembly; payload is not a UDP header). */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x2000u);
    CHECK(ip_rx_ok(f, flen) == 0);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* Nonzero fragment offset: same refusal. */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x0001u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* Reserved flag bit set (RFC 791: must be zero). */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x8000u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* 0.0.0.0 as source or destination is not a usable unicast endpoint. */
    flen = t_mk_udp(f, 0u, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    flen = t_mk_udp(f, T_PEER_IP, 0u, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());
    /* Bad UDP checksum (existing fail-closed control). */
    flen = t_mk_udp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, 49152, 53, hello, 5u, 20u, 64u, 0x4000u);
    f[flen - 1] ^= 0xFFu;
    CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP && t_udp_empty());

    /* ---- ICMP echo (RFC 792): reply gate in stack_icmp.h ---- */
    {
        static const uint8_t pay[4] = {0xDEu, 0xADu, 0xBEu, 0xEFu};
        uint8_t rep[64];
        unsigned long replen = 0;
        flen = t_mk_icmp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, ICMP_ECHO_REQUEST, 0x1234u, 0x0007u, pay,
                          sizeof(pay), 33u);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_ICMP);
        CHECK(net_stack_icmp_reply(f, flen, rep, &replen) == 0);
        CHECK(replen == flen);
        CHECK(rep[34] == ICMP_ECHO_REPLY && rep[35] == 0u);
        CHECK(rep[22] == IP_TTL_DEFAULT); /* reply is a fresh datagram */
        CHECK(rep[23] == IP_PROTO_ICMP);
        CHECK(net_ip_checksum(rep + ETH_HDR_LEN, 20u) == 0u);
        CHECK(net_icmp_checksum(rep + 34, 8u + sizeof(pay)) == 0u);
        CHECK(memcmp(rep + 42, pay, sizeof(pay)) == 0);
        CHECK(memcmp(rep, t_peer_mac, 6) == 0); /* dst MAC swapped back to peer */
        CHECK(memcmp(rep + 6, NET_MAC_SELF, 6) == 0);
        /* Corrupt IP checksum: refused. */
        flen = t_mk_icmp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, ICMP_ECHO_REQUEST, 0x1234u, 0x0007u, pay,
                          sizeof(pay), 64u);
        f[15] ^= 0x01u;
        CHECK(net_stack_icmp_reply(f, flen, rep, &replen) < 0);
        CHECK(net_stack_rx(f, flen) == NET_CLASS_DROP);
        /* Corrupt ICMP payload: ICMP checksum now invalid, still refused
         * (the reply builder must verify before it answers). */
        flen = t_mk_icmp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, ICMP_ECHO_REQUEST, 0x1234u, 0x0007u, pay,
                          sizeof(pay), 64u);
        f[42] ^= 0xFFu;
        CHECK(net_stack_rx(f, flen) == NET_CLASS_ICMP); /* classify is shape-only */
        CHECK(net_stack_icmp_reply(f, flen, rep, &replen) < 0);
        /* Unsupported destination: not addressed to us. */
        flen = t_mk_icmp(f, T_PEER_IP, T_GW_IP, ICMP_ECHO_REQUEST, 0x1234u, 0x0007u, pay, sizeof(pay), 64u);
        CHECK(net_stack_icmp_reply(f, flen, rep, &replen) < 0);
        /* An echo reply is never answered with another reply. */
        flen = t_mk_icmp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, ICMP_ECHO_REPLY, 0x1234u, 0x0007u, pay, sizeof(pay),
                          64u);
        CHECK(net_stack_icmp_reply(f, flen, rep, &replen) < 0);
        /* Total length covers the IP header only: no room for the ICMP
         * header inside the datagram, whatever the buffer length says. */
        flen = t_mk_icmp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, ICMP_ECHO_REQUEST, 0x1234u, 0x0007u, pay,
                          sizeof(pay), 64u);
        f[16] = 0u;
        f[17] = 20u;
        t_fix_ip(f, 20u);
        CHECK(net_stack_icmp_reply(f, flen, rep, &replen) < 0);
        /* Fragmented echo request: refused like every other protocol. */
        flen = t_mk_icmp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, ICMP_ECHO_REQUEST, 0x1234u, 0x0007u, pay,
                          sizeof(pay), 64u);
        f[20] = 0x20u;
        t_fix_ip(f, 20u);
        CHECK(net_stack_icmp_reply(f, flen, rep, &replen) < 0);
        /* Bad output arguments. */
        flen = t_mk_icmp(f, T_PEER_IP, (uint32_t)NET_IP_SELF, ICMP_ECHO_REQUEST, 0x1234u, 0x0007u, pay,
                          sizeof(pay), 64u);
        CHECK(net_stack_icmp_reply(f, flen, 0, &replen) < 0);
        CHECK(net_stack_icmp_reply(f, flen, rep, 0) < 0);
        CHECK(net_stack_icmp_reply(0, flen, rep, &replen) < 0);
    }

    /* ---- ARP cache (RFC 826): learn rules, expiry, builders ---- */
    {
        static const uint8_t pmac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x09};
        static const uint8_t pmac2[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x0A};
        static const uint8_t amac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x66};
        uint8_t out[42];
        uint8_t rmac[6];
        /* Seed: gateway present, strangers absent, NULL sink refused. */
        net_arp_init();
        CHECK(net_arp_lookup(NET_IP_GW, mac) == 0);
        CHECK(memcmp(mac, NET_MAC_GW, 6) == 0);
        CHECK(net_arp_lookup(0x0A000263u, mac) < 0);
        CHECK(net_arp_lookup(NET_IP_GW, 0) < 0);
        CHECK(net_arp_need_reply(&rip, rmac) == 0);
        /* Reply addressed to us: sender learned (the parked-send case). */
        t_mk_arp(f, NET_MAC_SELF, pmac, 2u, pmac, 0x0A000209u, NET_MAC_SELF, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) == 0 && memcmp(mac, pmac, 6) == 0);
        /* Refresh: a second reply rewrites the MAC. */
        t_mk_arp(f, NET_MAC_SELF, pmac2, 2u, pmac2, 0x0A000209u, NET_MAC_SELF, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) == 0 && memcmp(mac, pmac2, 6) == 0);
        /* Reply addressed to another host: existing entry updated (RFC 826
         * update step), but no new entry created for a stranger. */
        t_mk_arp(f, NET_MAC_SELF, pmac, 2u, pmac, 0x0A000209u, NET_MAC_SELF, 0x0A000263u);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) == 0 && memcmp(mac, pmac, 6) == 0);
        net_arp_init();
        t_mk_arp(f, NET_MAC_SELF, pmac, 2u, pmac, 0x0A000209u, NET_MAC_SELF, 0x0A000263u);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) < 0);
        /* Request for us: sender learned, exactly one reply armed. Padded
         * (60B minimum Ethernet frame) form learns identically. */
        t_mk_arp(f, t_bcast_mac, pmac, 1u, pmac, 0x0A000209u, t_zero_mac, (uint32_t)NET_IP_SELF);
        memset(f + NET_ARP_FRAME_LEN, 0, 60u - NET_ARP_FRAME_LEN);
        net_arp_learn(f, 60u);
        CHECK(net_arp_lookup(0x0A000209u, mac) == 0 && memcmp(mac, pmac, 6) == 0);
        CHECK(net_arp_need_reply(&rip, rmac) == 1 && rip == 0x0A000209u && memcmp(rmac, pmac, 6) == 0);
        CHECK(net_arp_need_reply(&rip, rmac) == 0);
        /* Request for another host: dropped, no learn, no reply (pinned
         * contract, same as test_net_stack). */
        net_arp_init();
        t_mk_arp(f, t_bcast_mac, pmac, 1u, pmac, 0x0A000209u, t_zero_mac, 0x0A000263u);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) < 0);
        CHECK(net_arp_need_reply(&rip, rmac) == 0);
        /* Sender protocol address 0.0.0.0 (probe): format-valid (classify
         * tier) but never cached and never answered (acceptance tier). */
        t_mk_arp(f, t_bcast_mac, pmac, 1u, pmac, 0u, t_zero_mac, (uint32_t)NET_IP_SELF);
        CHECK(arp_hdr_ok(f, NET_ARP_FRAME_LEN) == 1);
        CHECK(arp_sender_ok(f, NET_ARP_FRAME_LEN) == 0);
        CHECK(net_classify(f, NET_ARP_FRAME_LEN) == NET_CLASS_ARP);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0u, mac) < 0);
        CHECK(net_arp_need_reply(&rip, rmac) == 0);
        /* Sender claiming OUR address: never cached against ourselves. */
        t_mk_arp(f, t_bcast_mac, amac, 1u, amac, (uint32_t)NET_IP_SELF, t_zero_mac, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup((uint32_t)NET_IP_SELF, mac) < 0);
        CHECK(net_arp_need_reply(&rip, rmac) == 0);
        t_mk_arp(f, NET_MAC_SELF, amac, 2u, amac, (uint32_t)NET_IP_SELF, NET_MAC_SELF, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup((uint32_t)NET_IP_SELF, mac) < 0);
        /* Broadcast / zero sender hardware address: not a unicast source. */
        t_mk_arp(f, t_bcast_mac, t_bcast_mac, 1u, t_bcast_mac, 0x0A000209u, t_zero_mac, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) < 0);
        t_mk_arp(f, t_bcast_mac, t_zero_mac, 1u, t_zero_mac, 0x0A000209u, t_zero_mac, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) < 0);
        /* Ethernet source disagreeing with ARP sender hardware address:
         * one frame, two claimed sender addresses -> refused whole. */
        t_mk_arp(f, t_bcast_mac, amac, 1u, pmac, 0x0A000209u, t_zero_mac, (uint32_t)NET_IP_SELF);
        CHECK(arp_hdr_ok(f, NET_ARP_FRAME_LEN) == 1); /* shape tier */
        CHECK(arp_sender_ok(f, NET_ARP_FRAME_LEN) == 0); /* acceptance tier */
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_lookup(0x0A000209u, mac) < 0);
        CHECK(net_arp_need_reply(&rip, rmac) == 0);
        /* Short frame ignored, entry intact. */
        t_mk_arp(f, NET_MAC_SELF, pmac, 2u, pmac, 0x0A000209u, NET_MAC_SELF, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        net_arp_learn(f, 20u);
        CHECK(net_arp_lookup(0x0A000209u, mac) == 0);
        /* Expiry boundary: valid at exactly the timeout, gone one tick past. */
        net_arp_init();
        net_arp_tick(1000u);
        t_mk_arp(f, NET_MAC_SELF, pmac, 2u, pmac, 0x0A000209u, NET_MAC_SELF, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        net_arp_tick(1000u + NET_ARP_TIMEOUT_TICKS);
        CHECK(net_arp_lookup(0x0A000209u, mac) == 0);
        net_arp_tick(1000u + NET_ARP_TIMEOUT_TICKS + 1u);
        CHECK(net_arp_lookup(0x0A000209u, mac) < 0);
        /* Invalidate drops exactly one entry. */
        net_arp_init();
        net_arp_invalidate(NET_IP_GW);
        CHECK(net_arp_lookup(NET_IP_GW, mac) < 0);
        /* Reply builder: byte-exact vector + refusals. */
        net_arp_init();
        t_mk_arp(f, t_bcast_mac, pmac, 1u, pmac, 0x0A000209u, t_zero_mac, (uint32_t)NET_IP_SELF);
        CHECK(net_arp_build_reply(f, NET_ARP_FRAME_LEN, out) == (int)NET_ARP_FRAME_LEN);
        CHECK(memcmp(out, pmac, 6) == 0); /* dst = sender hardware address */
        CHECK(memcmp(out + 6, NET_MAC_SELF, 6) == 0);
        CHECK(out[12] == 0x08u && out[13] == 0x06u);
        CHECK(out[20] == 0x00u && out[21] == 0x02u);
        CHECK(memcmp(out + 22, NET_MAC_SELF, 6) == 0);
        CHECK(out[28] == 0x0Au && out[29] == 0x00u && out[30] == 0x02u && out[31] == 0x0Fu);
        CHECK(memcmp(out + 32, pmac, 6) == 0);
        CHECK(out[38] == 0x0Au && out[39] == 0x00u && out[40] == 0x02u && out[41] == 0x09u);
        CHECK(net_arp_build_reply(f, 20u, out) < 0);
        CHECK(net_arp_build_reply(f, NET_ARP_FRAME_LEN, 0) < 0);
        CHECK(net_arp_build_reply(0, NET_ARP_FRAME_LEN, out) < 0);
        t_mk_arp(f, t_bcast_mac, pmac, 1u, pmac, 0x0A000209u, t_zero_mac, 0x0A000263u);
        CHECK(net_arp_build_reply(f, NET_ARP_FRAME_LEN, out) < 0); /* not us */
        t_mk_arp(f, NET_MAC_SELF, pmac, 2u, pmac, 0x0A000209u, NET_MAC_SELF, (uint32_t)NET_IP_SELF);
        CHECK(net_arp_build_reply(f, NET_ARP_FRAME_LEN, out) < 0); /* reply, not request */
        /* Request builder: broadcast request for the target, refusals. */
        CHECK(net_arp_build_request(T_GW_IP, out) == (int)NET_ARP_FRAME_LEN);
        CHECK(memcmp(out, t_bcast_mac, 6) == 0);
        CHECK(memcmp(out + 6, NET_MAC_SELF, 6) == 0);
        CHECK(out[12] == 0x08u && out[13] == 0x06u && out[21] == 0x01u);
        CHECK(out[38] == 0x0Au && out[39] == 0x00u && out[40] == 0x02u && out[41] == 0x02u);
        CHECK(net_arp_build_request(0u, out) < 0);
        CHECK(net_arp_build_request(T_GW_IP, 0) < 0);
    }

    /* ---- Next-hop / gateway resolution (subnet-aware, fail closed) ---- */
    {
        static const uint8_t pmac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x09};
        net_arp_init();
        /* Off-link destination resolves through the seeded gateway. */
        CHECK(net_arp_next_hop(0x08080808u, mac) == 0); /* 8.8.8.8 */
        CHECK(memcmp(mac, NET_MAC_GW, 6) == 0);
        /* On-link destination with no entry: miss (caller ARPs for the peer
         * itself; a gateway MAC here would blackhole the peer). */
        CHECK(net_arp_next_hop(0x0A000263u, mac) < 0); /* 10.0.2.99, same /24 */
        /* On-link destination once learned: its own MAC. */
        t_mk_arp(f, NET_MAC_SELF, pmac, 2u, pmac, 0x0A000263u, NET_MAC_SELF, (uint32_t)NET_IP_SELF);
        net_arp_learn(f, NET_ARP_FRAME_LEN);
        CHECK(net_arp_next_hop(0x0A000263u, mac) == 0 && memcmp(mac, pmac, 6) == 0);
        /* Gateway itself is on-link. */
        CHECK(net_arp_next_hop(NET_IP_GW, mac) == 0 && memcmp(mac, NET_MAC_GW, 6) == 0);
        /* No route at all when the gateway entry is gone. */
        net_arp_invalidate(NET_IP_GW);
        CHECK(net_arp_next_hop(0x08080808u, mac) < 0);
        /* Zero destination and NULL sink refused. */
        CHECK(net_arp_next_hop(0u, mac) < 0);
        CHECK(net_arp_next_hop(0x08080808u, 0) < 0);
        net_arp_init();
    }

    (void)rip;
    printf("PASS: test_net_ip\n");
    return 0;
}
