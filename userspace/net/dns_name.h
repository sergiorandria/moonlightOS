/*
 * dns_name.h - bounded NAME skip with one validated compression pointer.
 *
 * Verbatim split from dns.c; included only by dns.c in each
 * including unity build. Not standalone: shares DNS constants from
 * dns.h and helpers defined in earlier unity headers.
 */
#ifndef NET_DNS_NAME_H
#define NET_DNS_NAME_H

/* Skip one NAME field at *off (labels and/or one trailing 0xC0 pointer).
 * A pointer terminates the name; its target must lie inside the message
 * and must itself be a plain label sequence (no second pointer level,
 * which keeps parsing bounded and pointer chains rejected). */
static int dns_skip_name(const uint8_t *m, unsigned long len, unsigned long *off)
{
    unsigned long o = *off;
    unsigned steps = 0;
    for (;;)
    {
        uint8_t b;
        unsigned long ptr, p;
        unsigned psteps = 0;
        if (o >= len)
            return -1;
        b = m[o];
        if ((b & 0xC0u) == 0xC0u)
        {
            if (o + 1u >= len)
                return -1;
            ptr = (((unsigned long)(b & 0x3Fu)) << 8) | (unsigned long)m[o + 1u];
            if (ptr >= len)
                return -1;
            /* Validate the one allowed level: plain labels to a root. */
            p = ptr;
            for (;;)
            {
                uint8_t pb;
                if (p >= len)
                    return -1;
                pb = m[p];
                if ((pb & 0xC0u) == 0xC0u)
                    return -1;
                if (pb & 0xC0u)
                    return -1;
                if (pb == 0u)
                    break;
                if (pb > NET_DNS_LABEL_MAX)
                    return -1;
                if (p + 1u + (unsigned long)pb >= len + 1u)
                    return -1;
                p += 1u + (unsigned long)pb;
                if (++psteps > 128u)
                    return -1;
            }
            *off = o + 2u;
            return 0;
        }
        if (b & 0xC0u)
            return -1;
        if (b == 0u)
        {
            *off = o + 1u;
            return 0;
        }
        if (b > NET_DNS_LABEL_MAX)
            return -1;
        if (o + 1u + (unsigned long)b >= len + 1u)
            return -1;
        o += 1u + (unsigned long)b;
        if (++steps > 128u)
            return -1;
    }
}

#endif /* NET_DNS_NAME_H */
