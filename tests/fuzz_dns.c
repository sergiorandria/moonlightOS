/* fuzz_dns.c - adversarial pass over the shipping DNS parser/builder
 * (userspace/net/dns.c, included directly: it is pure and libc-free).
 *
 * Properties asserted for EVERY input (seeded LCG, deterministic):
 *  - parse_a returns only {0, -NET_ERR_TRUNC, -NET_ERR_EMPTY};
 *  - on error, *out_ip is untouched (sentinel preserved);
 *  - build_query with a contract-size (512) buffer never writes past
 *    it (canary bytes), and reports out_len <= 512 on success;
 *  - the unmutated template parses to its known A record (anchor,
 *    so a vacuous always-error parser cannot pass).
 * Run under ASan in the gate: heap-exact buffers make any overread
 * of a truncated/lying length field a hard failure.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../userspace/net/dns.c"

static uint32_t rng_state = 0xD15EA5Eu;
static uint32_t rng_next(void)
{
    rng_state = rng_state * 1103515245u + 12345u;
    return rng_state >> 8;
}
static uint32_t rng_range(uint32_t lo, uint32_t hi)
{
    return lo + rng_next() % (hi - lo + 1u);
}

#define SENTINEL 0xA5A5A5A5u

static int fails;
#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                                  \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            fails++;                                                                                                   \
            if (fails > 4)                                                                                             \
                exit(1);                                                                                               \
        }                                                                                                              \
    } while (0)

/* Valid response: 1 question (example.com), 1 A answer via 0xC00C. */
static unsigned template_resp(uint8_t *m)
{
    unsigned o = 0;
    m[o++] = 0x12; m[o++] = 0x34; /* id */
    m[o++] = 0x81; m[o++] = 0x80; /* flags: QR|RD|RA */
    m[o++] = 0x00; m[o++] = 0x01; /* qd */
    m[o++] = 0x00; m[o++] = 0x01; /* an */
    m[o++] = 0x00; m[o++] = 0x00;
    m[o++] = 0x00; m[o++] = 0x00;
    m[o++] = 7; memcpy(m + o, "example", 7); o += 7;
    m[o++] = 3; memcpy(m + o, "com", 3); o += 3;
    m[o++] = 0;
    m[o++] = 0; m[o++] = 1; /* qtype */
    m[o++] = 0; m[o++] = 1; /* qclass */
    m[o++] = 0xC0; m[o++] = 0x0C; /* answer name -> offset 12 */
    m[o++] = 0; m[o++] = 1;
    m[o++] = 0; m[o++] = 1;
    m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = 60; /* ttl */
    m[o++] = 0; m[o++] = 4; /* rdlen */
    m[o++] = 93; m[o++] = 184; m[o++] = 216; m[o++] = 34;
    return o;
}

static void check_parse(const uint8_t *m, unsigned long len)
{
    uint32_t ip = SENTINEL;
    int rc = net_dns_parse_a(m, len, &ip);
    CHECK(rc == 0 || rc == -(int)NET_ERR_TRUNC || rc == -(int)NET_ERR_EMPTY);
    if (rc != 0)
        CHECK(ip == SENTINEL);
}

int main(void)
{
    uint8_t tmpl[128];
    unsigned tlen = template_resp(tmpl);

    /* Anchor: template parses to the known address. */
    {
        uint32_t ip = 0;
        CHECK(net_dns_parse_a(tmpl, tlen, &ip) == 0);
        CHECK(ip == 0x5DB8D822u); /* 93.184.216.34 */
    }

    /* 1) Pure random buffers, heap-exact so ASan sees any overread. */
    for (unsigned i = 0; i < 60000u; i++)
    {
        unsigned len = rng_range(0, 600);
        uint8_t *m = malloc(len ? len : 1);
        if (!m)
            return 1;
        for (unsigned k = 0; k < len; k++) /* bound: len <= 600 */
            m[k] = (uint8_t)rng_next();
        check_parse(m, len);
        free(m);
    }

    /* 2) Mutated + truncated template (biased at length/count fields). */
    for (unsigned i = 0; i < 60000u; i++)
    {
        uint8_t m[128];
        unsigned len = tlen;
        unsigned muts = rng_range(1, 8);
        memcpy(m, tmpl, tlen);
        for (unsigned k = 0; k < muts; k++) /* bound: muts <= 8 */
        {
            unsigned pos = rng_range(0, tlen - 1u);
            m[pos] = (uint8_t)rng_next();
        }
        if (rng_next() & 1u)
            len = rng_range(0, tlen);
        check_parse(m, len);
    }

    /* 3) build_query: random names, canary-guarded contract buffer. */
    {
        static const char alpha[] = "abzABZ09.-_";
        for (unsigned i = 0; i < 40000u; i++)
        {
            char name[320];
            unsigned nlen = rng_range(0, 300);
            uint8_t *buf = malloc(NET_DNS_QUERY_MAX + 16u);
            unsigned long out_len = 0xFFFFu;
            int rc;
            if (!buf)
                return 1;
            memset(buf, 0xEE, NET_DNS_QUERY_MAX + 16u);
            for (unsigned k = 0; k < nlen; k++) /* bound: nlen <= 300 */
                name[k] = alpha[rng_next() % (sizeof(alpha) - 1u)];
            name[nlen] = '\0';
            rc = net_dns_build_query(name, (uint16_t)rng_next(), buf, &out_len);
            CHECK(rc == 0 || rc == -1);
            if (rc == 0)
                CHECK(out_len <= NET_DNS_QUERY_MAX);
            for (unsigned k = NET_DNS_QUERY_MAX; k < NET_DNS_QUERY_MAX + 16u; k++)
                CHECK(buf[k] == 0xEE); /* canary: no contract overflow */
            free(buf);
            if (fails)
                return 1;
        }
    }

    printf("fuzz_dns: PASS (anchor + 120k parse + 40k build, seeded)\n");
    return fails ? 1 : 0;
}
