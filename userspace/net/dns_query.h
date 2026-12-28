/*
 * dns_query.h - RFC 1035 A-query construction and label validation.
 *
 * Verbatim split from dns.c; included only by dns.c in each
 * including unity build. Not standalone: shares DNS constants from
 * dns.h and helpers defined in earlier unity headers.
 */
#ifndef NET_DNS_QUERY_H
#define NET_DNS_QUERY_H

int net_dns_build_query(const char *name, uint16_t txid, uint8_t *out, unsigned long *out_len)
{
    unsigned long n = 0;
    unsigned long m;
    unsigned long qname;
    unsigned long o;
    unsigned long lab_start;
    unsigned long i;
    unsigned long lab_len;
    if (!name || !out || !out_len)
        return -1;
    while (name[n] != '\0')
        n++;
    if (n == 0u || n > NET_DNS_NAME_MAX)
        return -1;
    /* Strip one trailing dot; a lone "." queries the root. */
    m = n;
    if (name[n - 1u] == '.')
        m = n - 1u;
    if (m == 0u)
    {
        out[0] = (uint8_t)(txid >> 8);
        out[1] = (uint8_t)(txid & 0xFFu);
        out[2] = 0x01;
        out[3] = 0x00;
        out[4] = 0x00;
        out[5] = 0x01;
        out[6] = 0x00;
        out[7] = 0x00;
        out[8] = 0x00;
        out[9] = 0x00;
        out[10] = 0x00;
        out[11] = 0x00;
        out[12] = 0x00;
        out[13] = 0x00;
        out[14] = 0x01;
        out[15] = 0x00;
        out[16] = 0x01;
        *out_len = 17u;
        return 0;
    }
    /* Validate label structure: 1..63 bytes per label, no empties. */
    lab_len = 0;
    for (i = 0; i < m; i++)
    {
        if (name[i] == '.')
        {
            if (lab_len == 0u || lab_len > NET_DNS_LABEL_MAX)
                return -1;
            lab_len = 0;
        }
        else
        {
            lab_len++;
            if (lab_len > NET_DNS_LABEL_MAX)
                return -1;
        }
    }
    if (lab_len == 0u || lab_len > NET_DNS_LABEL_MAX)
        return -1;
    /* Wire QNAME length is m chars + 1 leading length byte + 1 root. */
    qname = m + 2u;
    if (qname > NET_DNS_NAME_MAX)
        return -1;
    out[0] = (uint8_t)(txid >> 8);
    out[1] = (uint8_t)(txid & 0xFFu);
    out[2] = 0x01;
    out[3] = 0x00;
    out[4] = 0x00;
    out[5] = 0x01;
    out[6] = 0x00;
    out[7] = 0x00;
    out[8] = 0x00;
    out[9] = 0x00;
    out[10] = 0x00;
    out[11] = 0x00;
    o = 12u;
    lab_start = 0;
    for (i = 0; i <= m; i++)
    {
        unsigned long k;
        if (i < m && name[i] != '.')
            continue;
        lab_len = i - lab_start;
        out[o] = (uint8_t)lab_len;
        o++;
        for (k = 0; k < lab_len; k++)
        {
            out[o] = (uint8_t)name[lab_start + k];
            o++;
        }
        lab_start = i + 1u;
    }
    out[o] = 0x00;
    o++;
    out[o] = 0x00;
    out[o + 1u] = (uint8_t)NET_DNS_QTYPE_A;
    out[o + 2u] = 0x00;
    out[o + 3u] = (uint8_t)NET_DNS_QCLASS_IN;
    o += 4u;
    *out_len = o;
    return 0;
}

#endif /* NET_DNS_QUERY_H */
