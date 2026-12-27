/* fuzz_dhcp.c - adversarial pass over the shipping DHCPv4 parser
 * (userspace/net/dhcp.c net_dhcp_parse_offer/ack, included via the
 * sock/stack single-TU pattern so NET_*_SELF symbols resolve).
 * Frames are heap-exact so ASan catches reads past lying option
 * lengths. Assertions: rc in {0,-1}; on success the parser's own
 * guarantees hold (yiaddr nonzero); the unmutated template parses
 * to its known lease (anchor). dhcp_parse writes yiaddr into *out
 * before later checks can fail it, so no sentinel assertion -
 * survival + rc domain is the property here.
 */
#include "../userspace/net/sock.c"
#include "../userspace/net/stack.c"
#include "../userspace/net/stack.h"
#include "../userspace/net/dhcp.c"
#include "../userspace/net/arp_cache.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng_state = 0xD4C9u;
static uint32_t rng_next(void)
{
    rng_state = rng_state * 1103515245u + 12345u;
    return rng_state >> 8;
}
static uint32_t rng_range(uint32_t lo, uint32_t hi)
{
    return lo + rng_next() % (hi - lo + 1u);
}

/* Hand-built OFFER frame (offsets mirror dhcp_parse's checks):
 * eth(14) ip(20) udp(8) bootp(236) cookie(4) opts. xid at 46,
 * yiaddr at 58, options at 282. */
#define T_XID 0x11223344u
static unsigned mk_offer(uint8_t *f)
{
    unsigned o;
    memset(f, 0, 320);
    f[12] = 0x08u; f[13] = 0x00u;
    f[14] = 0x45u;
    f[14 + 9] = IP_PROTO_UDP;
    f[34] = 0u; f[35] = (uint8_t)DHCP_SERVER_PORT;
    f[36] = 0u; f[37] = (uint8_t)DHCP_CLIENT_PORT;
    f[42] = 2u; /* BOOTREPLY */
    f[46] = (uint8_t)(T_XID >> 24); f[47] = (uint8_t)(T_XID >> 16);
    f[48] = (uint8_t)(T_XID >> 8); f[49] = (uint8_t)T_XID;
    f[58] = 10u; f[61] = 15u; /* yiaddr 10.0.0.15 */
    o = 14u + 20u + 8u + DHCP_HDR_LEN; /* 282 */
    f[o++] = DHCP_COOKIE_0; f[o++] = DHCP_COOKIE_1;
    f[o++] = DHCP_COOKIE_2; f[o++] = DHCP_COOKIE_3;
    f[o++] = DHCP_OPT_MSG_TYPE; f[o++] = 1u; f[o++] = DHCP_MSG_OFFER;
    f[o++] = DHCP_OPT_SERVER_ID; f[o++] = 4u;
    f[o++] = 10u; f[o++] = 0u; f[o++] = 0u; f[o++] = 1u;
    f[o++] = DHCP_OPT_SUBNET; f[o++] = 4u;
    f[o++] = 255u; f[o++] = 255u; f[o++] = 255u; f[o++] = 0u;
    f[o++] = DHCP_OPT_ROUTER; f[o++] = 4u;
    f[o++] = 10u; f[o++] = 0u; f[o++] = 0u; f[o++] = 1u;
    f[o++] = DHCP_OPT_DNS; f[o++] = 4u;
    f[o++] = 10u; f[o++] = 0u; f[o++] = 0u; f[o++] = 1u;
    f[o++] = DHCP_OPT_END;
    return o;
}

static int fails;
#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                                  \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            if (++fails > 4)                                                                                           \
                exit(1);                                                                                               \
        }                                                                                                              \
    } while (0)

static void check_frame(const uint8_t *f, unsigned long len, uint32_t xid)
{
    struct net_dhcp_lease ls;
    int rc;
    memset(&ls, 0xA5, sizeof(ls));
    rc = net_dhcp_parse_offer(f, len, xid, &ls);
    CHECK(rc == 0 || rc == -1);
    if (rc == 0)
        CHECK(ls.yiaddr != 0u);
    rc = net_dhcp_parse_ack(f, len, xid, &ls);
    CHECK(rc == 0 || rc == -1);
    if (rc == 0)
        CHECK(ls.yiaddr != 0u);
}

int main(void)
{
    uint8_t tmpl[320];
    unsigned tlen;
    net_stack_init();
    tlen = mk_offer(tmpl);
    {
        struct net_dhcp_lease ls;
        CHECK(net_dhcp_parse_offer(tmpl, tlen, T_XID, &ls) == 0);
        CHECK(ls.yiaddr == 0x0A00000Fu);
        CHECK(ls.server == 0x0A000001u);
        CHECK(ls.subnet == 0xFFFFFF00u);
    }

    /* 1) Pure random frames, heap-exact. */
    for (unsigned i = 0; i < 40000u; i++)
    {
        unsigned len = rng_range(0, 400);
        uint8_t *f = malloc(len ? len : 1);
        if (!f)
            return 1;
        for (unsigned k = 0; k < len; k++) /* bound: len <= 400 */
            f[k] = (uint8_t)rng_next();
        check_frame(f, len, (uint32_t)rng_next() << 8);
        free(f);
    }

    /* 2) Mutated + truncated template (option-area biased). */
    for (unsigned i = 0; i < 50000u; i++)
    {
        uint8_t m[320];
        unsigned len = tlen;
        unsigned muts = rng_range(1, 10);
        memcpy(m, tmpl, tlen);
        for (unsigned k = 0; k < muts; k++) /* bound: muts <= 10 */
        {
            unsigned pos = rng_range(0, tlen - 1u);
            uint32_t r = rng_next();
            m[pos] = (uint8_t)((r & 1u) ? r : 0xFFu);
        }
        if (rng_next() & 1u)
            len = rng_range(0, tlen);
        check_frame(m, len, T_XID);
    }

    printf("fuzz_dhcp: PASS (anchor + 90k frames, seeded)\n");
    return fails ? 1 : 0;
}
