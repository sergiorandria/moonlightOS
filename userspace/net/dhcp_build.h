/*
 * dhcp_build.h - DISCOVER and REQUEST option builders.
 *
 * Verbatim split from dhcp.c; included only by dhcp.c in each
 * including unity build. Not standalone: shares DHCP constants,
 * lease state and frame helpers from earlier unity headers.
 */
#ifndef NET_DHCP_BUILD_H
#define NET_DHCP_BUILD_H

int net_dhcp_build_discover(uint32_t xid, uint8_t *out, unsigned long *outlen)
{
    uint8_t b[DHCP_HDR_LEN];
    uint8_t o[16];
    unsigned n = 0;
    if (!out || !outlen)
        return -1;
    dhcp_hdr_init(b, xid);
    o[n++] = (uint8_t)DHCP_OPT_MSG_TYPE;
    o[n++] = 1u;
    o[n++] = (uint8_t)DHCP_MSG_DISCOVER;
    o[n++] = (uint8_t)DHCP_OPT_PARAM_REQ;
    o[n++] = 4u;
    o[n++] = (uint8_t)DHCP_OPT_SUBNET;
    o[n++] = (uint8_t)DHCP_OPT_ROUTER;
    o[n++] = (uint8_t)DHCP_OPT_DNS;
    o[n++] = (uint8_t)DHCP_OPT_LEASE;
    o[n++] = (uint8_t)DHCP_OPT_END;
    return dhcp_frame(b, o, n, out, outlen);
}

int net_dhcp_build_request(uint32_t xid, const struct net_dhcp_lease *ls, uint8_t *out,
                           unsigned long *outlen)
{
    uint8_t b[DHCP_HDR_LEN];
    uint8_t o[32];
    unsigned n = 0;
    if (!ls || !out || !outlen || ls->yiaddr == 0u || ls->server == 0u)
        return -1;
    dhcp_hdr_init(b, xid);
    o[n++] = (uint8_t)DHCP_OPT_MSG_TYPE;
    o[n++] = 1u;
    o[n++] = (uint8_t)DHCP_MSG_REQUEST;
    o[n++] = (uint8_t)DHCP_OPT_REQ_IP;
    o[n++] = 4u;
    o[n++] = (uint8_t)(ls->yiaddr >> 24);
    o[n++] = (uint8_t)(ls->yiaddr >> 16);
    o[n++] = (uint8_t)(ls->yiaddr >> 8);
    o[n++] = (uint8_t)ls->yiaddr;
    o[n++] = (uint8_t)DHCP_OPT_SERVER_ID;
    o[n++] = 4u;
    o[n++] = (uint8_t)(ls->server >> 24);
    o[n++] = (uint8_t)(ls->server >> 16);
    o[n++] = (uint8_t)(ls->server >> 8);
    o[n++] = (uint8_t)ls->server;
    o[n++] = (uint8_t)DHCP_OPT_PARAM_REQ;
    o[n++] = 4u;
    o[n++] = (uint8_t)DHCP_OPT_SUBNET;
    o[n++] = (uint8_t)DHCP_OPT_ROUTER;
    o[n++] = (uint8_t)DHCP_OPT_DNS;
    o[n++] = (uint8_t)DHCP_OPT_LEASE;
    o[n++] = (uint8_t)DHCP_OPT_END;
    return dhcp_frame(b, o, n, out, outlen);
}

#endif /* NET_DHCP_BUILD_H */
