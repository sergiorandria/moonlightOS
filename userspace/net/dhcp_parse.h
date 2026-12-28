/*
 * dhcp_parse.h - shared OFFER and ACK validation.
 *
 * Verbatim split from dhcp.c; included only by dhcp.c in each
 * including unity build. Not standalone: shares DHCP constants,
 * lease state and frame helpers from earlier unity headers.
 */
#ifndef NET_DHCP_PARSE_H
#define NET_DHCP_PARSE_H

/* Shared OFFER/ACK validation: cookie, xid, yiaddr, type, server-id. */
static int dhcp_parse(const uint8_t *f, unsigned long len, uint32_t xid, int want_type,
                      struct net_dhcp_lease *out)
{
    unsigned long blen;
    const uint8_t *opts;
    const uint8_t *v = 0;
    unsigned vl = 0;
    int type;
    if (!f || !out || len < (unsigned long)ETH_HDR_LEN + 20u + 8u + DHCP_HDR_LEN + 4u)
        return -1;
    if (f[12] != 0x08u || f[13] != 0x00u)
        return -1;
    if (f[14 + 9] != IP_PROTO_UDP)
        return -1;
    if (f[34] != 0u || f[35] != (uint8_t)DHCP_SERVER_PORT)
        return -1;
    if (f[36] != 0u || f[37] != (uint8_t)DHCP_CLIENT_PORT)
        return -1;
    if (f[42] != 2u) /* BOOTREPLY op */
        return -1;
    if (dhcp_ip_at(f, 46) != xid)
        return -1;
    out->yiaddr = dhcp_ip_at(f, 58);
    if (out->yiaddr == 0u)
        return -1;
    blen = len - ((unsigned long)ETH_HDR_LEN + 20u + 8u + DHCP_HDR_LEN);
    opts = f + ETH_HDR_LEN + 20u + 8u + DHCP_HDR_LEN;
    if (opts[0] != DHCP_COOKIE_0 || opts[1] != DHCP_COOKIE_1 || opts[2] != DHCP_COOKIE_2 ||
        opts[3] != DHCP_COOKIE_3)
        return -1;
    type = dhcp_scan(opts + 4, (unsigned)(blen - 4u), DHCP_OPT_SERVER_ID, &v, &vl);
    if (type != want_type || !v || vl != 4u)
        return -1;
    out->server = dhcp_ip_at(v, 0);
    out->subnet = 0xFFFFFF00u;
    out->router = out->server;
    out->dns = out->server;
    out->lease_sec = 3600u;
    if (dhcp_scan(opts + 4, (unsigned)(blen - 4u), DHCP_OPT_SUBNET, &v, &vl) == want_type && v &&
        vl == 4u)
        out->subnet = dhcp_ip_at(v, 0);
    if (dhcp_scan(opts + 4, (unsigned)(blen - 4u), DHCP_OPT_ROUTER, &v, &vl) == want_type && v &&
        vl == 4u)
        out->router = dhcp_ip_at(v, 0);
    if (dhcp_scan(opts + 4, (unsigned)(blen - 4u), DHCP_OPT_DNS, &v, &vl) == want_type && v &&
        vl == 4u)
        out->dns = dhcp_ip_at(v, 0);
    if (dhcp_scan(opts + 4, (unsigned)(blen - 4u), DHCP_OPT_LEASE, &v, &vl) == want_type && v &&
        vl == 4u)
        out->lease_sec = dhcp_ip_at(v, 0);
    return 0;
}

#endif /* NET_DHCP_PARSE_H */
