/*
 * dns_parse.h - first-A answer parsing.
 *
 * Verbatim split from dns.c; included only by dns.c in each
 * including unity build. Not standalone: shares DNS constants from
 * dns.h and helpers defined in earlier unity headers.
 */
#ifndef NET_DNS_PARSE_H
#define NET_DNS_PARSE_H

int net_dns_parse_a(const uint8_t *resp, unsigned long len, uint32_t *out_ip)
{
    unsigned long o;
    unsigned qd, an, i;
    uint16_t flags;
    if (!resp || !out_ip)
        return -(NET_ERR_TRUNC);
    if (len < 12u)
        return -(NET_ERR_TRUNC);
    flags = (uint16_t)(((uint16_t)resp[2] << 8) | (uint16_t)resp[3]);
    if (flags & 0x0200u)
        return -(NET_ERR_TRUNC);
    qd = (unsigned)(((unsigned)resp[4] << 8) | (unsigned)resp[5]);
    an = (unsigned)(((unsigned)resp[6] << 8) | (unsigned)resp[7]);
    o = 12u;
    for (i = 0; i < qd; i++)
    {
        if (dns_skip_name(resp, len, &o) != 0)
            return -(NET_ERR_TRUNC);
        if (o + 4u > len)
            return -(NET_ERR_TRUNC);
        o += 4u;
    }
    for (i = 0; i < an; i++)
    {
        uint16_t type, class, rdlen;
        if (dns_skip_name(resp, len, &o) != 0)
            return -(NET_ERR_TRUNC);
        if (o + 10u > len)
            return -(NET_ERR_TRUNC);
        type = (uint16_t)(((uint16_t)resp[o] << 8) | (uint16_t)resp[o + 1u]);
        class = (uint16_t)(((uint16_t)resp[o + 2u] << 8) | (uint16_t)resp[o + 3u]);
        rdlen = (uint16_t)(((uint16_t)resp[o + 8u] << 8) | (uint16_t)resp[o + 9u]);
        o += 10u;
        if (o + (unsigned long)rdlen > len)
            return -(NET_ERR_TRUNC);
        if (type == (uint16_t)NET_DNS_QTYPE_A && class == (uint16_t)NET_DNS_QCLASS_IN &&
            rdlen == 4u)
        {
            *out_ip = ((uint32_t)resp[o] << 24) | ((uint32_t)resp[o + 1u] << 16) |
                      ((uint32_t)resp[o + 2u] << 8) | (uint32_t)resp[o + 3u];
            return 0;
        }
        o += (unsigned long)rdlen;
    }
    return -(NET_ERR_EMPTY);
}

#endif /* NET_DNS_PARSE_H */
