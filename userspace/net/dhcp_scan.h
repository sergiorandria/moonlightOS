/*
 * dhcp_scan.h - bounded DHCP option TLV scan.
 *
 * Verbatim split from dhcp.c; included only by dhcp.c in each
 * including unity build. Not standalone: shares DHCP constants,
 * lease state and frame helpers from earlier unity headers.
 */
#ifndef NET_DHCP_SCAN_H
#define NET_DHCP_SCAN_H

/* Bounded TLV scan (udhcpc discipline): END/PAD tolerant, zero-length
 * options skipped, overrun rejects. Returns message type or -1. */
static int dhcp_scan(const uint8_t *opts, unsigned olen, uint8_t want, const uint8_t **val,
                     unsigned *vlen)
{
    unsigned p = 0;
    int found_type = -1;
    if (val)
        *val = 0;
    if (vlen)
        *vlen = 0;
    while (p < olen)
    {
        uint8_t code = opts[p];
        unsigned len;
        if (code == DHCP_OPT_END)
            break;
        if (code == DHCP_OPT_PAD)
        {
            p++;
            continue;
        }
        if (p + 1 >= olen)
            return -1;
        len = opts[p + 1];
        if (len == 0u) /* udhcpc: skip zero-length (broken TrendNet peers) */
        {
            p += 2;
            continue;
        }
        if (p + 2 + len > olen)
            return -1;
        if (code == DHCP_OPT_MSG_TYPE && len == 1u)
            found_type = opts[p + 2];
        if (code == want && val && vlen)
        {
            *val = opts + p + 2;
            *vlen = len;
        }
        p += 2 + len;
    }
    return found_type;
}

#endif /* NET_DHCP_SCAN_H */
