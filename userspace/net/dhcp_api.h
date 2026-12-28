/*
 * dhcp_api.h - offer and ack entry points and lease application.
 *
 * Verbatim split from dhcp.c; included only by dhcp.c in each
 * including unity build. Not standalone: shares DHCP constants,
 * lease state and frame helpers from earlier unity headers.
 */
#ifndef NET_DHCP_API_H
#define NET_DHCP_API_H

int net_dhcp_parse_offer(const uint8_t *f, unsigned long len, uint32_t xid,
                         struct net_dhcp_lease *out)
{
    return dhcp_parse(f, len, xid, (int)DHCP_MSG_OFFER, out);
}

int net_dhcp_parse_ack(const uint8_t *f, unsigned long len, uint32_t xid,
                       struct net_dhcp_lease *out)
{
    return dhcp_parse(f, len, xid, (int)DHCP_MSG_ACK, out);
}

void net_dhcp_apply(const struct net_dhcp_lease *ls)
{
    if (!ls || ls->yiaddr == 0u)
        return;
    NET_IP_SELF = ls->yiaddr;
    NET_IP_GW = ls->router ? ls->router : ls->server;
    NET_IP_DNS = ls->dns ? ls->dns : NET_IP_GW;
    NET_IP_SUBNET = ls->subnet ? ls->subnet : 0xFFFFFF00u;
    /* Drop the boot-seeded gateway artifact (it carries our own MAC and
     * would blackhole the first real send); the true entry re-learns
     * from the first reply or ARP exchange. */
    net_arp_invalidate(NET_IP_GW);
}

#endif /* NET_DHCP_API_H */
