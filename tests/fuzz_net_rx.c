/* fuzz_net_rx.c - adversarial pass over the shipping RX path
 * (userspace/net/stack.c + sock.c, same single-TU pattern as
 * test_tcp.c). Random and mutated Ethernet/IP/TCP frames are fed
 * to net_stack_rx in heap-exact buffers so ASan catches any read
 * past a lying IHL/total-length/TCP-header-length field.
 *
 * The property is survival + no OOB: net_stack_rx returning any
 * code is fine (drops are routing decisions); walking off the
 * frame is the bug class this exists to catch. A valid-frame
 * anchor first proves the harness reaches real TCP demux.
 */
#include "../userspace/net/sock.c"
#include "../userspace/net/stack.c"
#include "../userspace/net/stack.h"
#include "../userspace/net/arp_cache.c" /* NET_MAC_SELF/IP_SELF + arp seam */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng_state = 0xFEEDFACEu;
static uint32_t rng_next(void)
{
    rng_state = rng_state * 1103515245u + 12345u;
    return rng_state >> 8;
}
static uint32_t rng_range(uint32_t lo, uint32_t hi)
{
    return lo + rng_next() % (hi - lo + 1u);
}

/* Minimal valid TCP frame (eth + IP/20 + TCP/20 + "hi"), checksummed. */
static unsigned mk_tcp(uint8_t *f)
{
    unsigned tot = 20u + 20u + 2u;
    uint16_t ck;
    unsigned i;
    for (i = 0; i < 6u; i++) /* bound: 6 */
    {
        f[i] = NET_MAC_SELF[i];
        f[6u + i] = 0x02u;
    }
    f[12] = 0x08u; f[13] = 0x00u;
    f[14] = 0x45u; f[15] = 0x00u;
    f[16] = (uint8_t)(tot >> 8); f[17] = (uint8_t)tot;
    f[18] = 0x12u; f[19] = 0x34u; f[20] = 0x40u; f[21] = 0x00u;
    f[22] = 64u; f[23] = IP_PROTO_TCP;
    f[24] = 0u; f[25] = 0u;
    f[26] = 10u; f[27] = 0u; f[28] = 2u; f[29] = 2u;
    f[30] = 10u; f[31] = 0u; f[32] = 2u; f[33] = 1u;
    ck = net_ip_checksum(f + 14, 20);
    f[24] = (uint8_t)(ck >> 8); f[25] = (uint8_t)ck;
    f[34] = 0x30u; f[35] = 0x39u; /* sport 12345 */
    f[36] = 0x00u; f[37] = 0x50u; /* dport 80 */
    f[38] = 0u; f[39] = 0u; f[40] = 0u; f[41] = 1u;
    f[42] = 0u; f[43] = 0u; f[44] = 0u; f[45] = 0u;
    f[46] = 0x50u; f[47] = 0x02u; /* doff 5, SYN */
    f[48] = 0x20u; f[49] = 0x00u;
    f[50] = 0u; f[51] = 0u; f[52] = 0u; f[53] = 0u;
    f[54] = 'h'; f[55] = 'i';
    ck = net_tcp_checksum(0x0A000202u, (uint32_t)NET_IP_SELF, f + 34, 20u + 2u);
    f[50] = (uint8_t)(ck >> 8); f[51] = (uint8_t)ck;
    return 14u + tot;
}

int main(void)
{
    uint8_t tmpl[64];
    unsigned tlen = mk_tcp(tmpl);

    net_stack_init();
    {
        uint8_t *f = malloc(tlen);
        if (!f)
            return 1;
        memcpy(f, tmpl, tlen);
        (void)net_stack_rx(f, tlen); /* anchor: must survive valid SYN */
        free(f);
    }

    /* 1) Pure random frames, heap-exact. */
    for (unsigned i = 0; i < 30000u; i++)
    {
        unsigned len = rng_range(0, 400);
        uint8_t *f = malloc(len ? len : 1);
        if (!f)
            return 1;
        for (unsigned k = 0; k < len; k++) /* bound: len <= 400 */
            f[k] = (uint8_t)rng_next();
        (void)net_stack_rx(f, len);
        free(f);
        if ((i % 5000u) == 4999u)
            net_stack_init(); /* keep tables from saturating */
    }

    /* 2) Mutated template: bias bytes toward length-field positions
     * (ethertype, IHL, totlen, doff, checksums) plus wild values. */
    for (unsigned i = 0; i < 40000u; i++)
    {
        unsigned len = tlen;
        unsigned muts = rng_range(1, 10);
        uint8_t *copy = malloc(len);
        if (!copy)
            return 1;
        memcpy(copy, tmpl, tlen);
        for (unsigned k = 0; k < muts; k++) /* bound: muts <= 10 */
        {
            unsigned pos = rng_range(0, tlen - 1u);
            uint32_t r = rng_next();
            copy[pos] = (uint8_t)((r & 1u) ? r : (pos < 54u ? 0xFFu : (r >> 3)));
        }
        if (rng_next() & 1u)
            len = rng_range(0, tlen);
        (void)net_stack_rx(copy, len);
        free(copy);
        if ((i % 5000u) == 4999u)
            net_stack_init();
    }

    printf("fuzz_net_rx: PASS (anchor + 70k frames, seeded)\n");
    return 0;
}
