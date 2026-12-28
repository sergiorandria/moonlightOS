/*
 * dhcp_hdr.h - frame lengths, address helpers and BOOTP header builder.
 *
 * Verbatim split from dhcp.c; included only by dhcp.c in each
 * including unity build. Not standalone: shares DHCP constants,
 * lease state and frame helpers from earlier unity headers.
 */
#ifndef NET_DHCP_HDR_H
#define NET_DHCP_HDR_H

#define DHCP_UDP_LEN (8u + DHCP_MIN_MSG)
#define DHCP_IP_TOT (20u + DHCP_UDP_LEN)

static uint32_t dhcp_ip_at(const uint8_t *f, unsigned o)
{
    return (uint32_t)(((uint32_t)f[o] << 24) | ((uint32_t)f[o + 1] << 16) |
                      ((uint32_t)f[o + 2] << 8) | (uint32_t)f[o + 3]);
}

static void dhcp_ip_put(uint8_t *f, unsigned o, uint32_t ip)
{
    f[o] = (uint8_t)(ip >> 24);
    f[o + 1] = (uint8_t)(ip >> 16);
    f[o + 2] = (uint8_t)(ip >> 8);
    f[o + 3] = (uint8_t)ip;
}

/* Fixed 236B BOOTP header with our MAC, broadcast flags, given xid. */
static void dhcp_hdr_init(uint8_t *b, uint32_t xid)
{
    unsigned i;
    for (i = 0; i < DHCP_HDR_LEN; i++)
        b[i] = 0;
    b[0] = (uint8_t)DHCP_OP_REQUEST;
    b[1] = (uint8_t)DHCP_HTYPE_ETH;
    b[2] = (uint8_t)DHCP_HLEN_ETH;
    b[3] = 0u;
    b[4] = (uint8_t)(xid >> 24);
    b[5] = (uint8_t)(xid >> 16);
    b[6] = (uint8_t)(xid >> 8);
    b[7] = (uint8_t)xid;
    b[10] = (uint8_t)(DHCP_FLAGS_BCAST >> 8);
    b[11] = (uint8_t)DHCP_FLAGS_BCAST;
    for (i = 0; i < 6u; i++)
        b[28 + i] = NET_MAC_SELF[i];
}

#endif /* NET_DHCP_HDR_H */
