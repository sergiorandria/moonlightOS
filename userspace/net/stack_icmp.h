/*
 * stack_icmp.h - ICMP echo reply builder.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_ICMP_H
#define STACK_ICMP_H

/* Build an echo reply for an inbound request to self (caller transmits).
 * Returns 0 with *outlen set, or -1 (not a for-self request). */
int net_stack_icmp_reply(const uint8_t *f, unsigned long len, uint8_t *out, unsigned long *outlen)
{
    unsigned ihl, off, i;
    uint16_t tot, ck;
    uint8_t m[6];
    if (!f || !out || !outlen || !icmp_hdr_ok(f, len))
        return -1;
    /* Same wire-acceptance gate as net_stack_rx: a corrupt IP header
     * (checksum, TTL, fragment) must not be answered. Direct callers
     * bypass net_stack_rx, so the gate lives here too, not only upstream.
     * ip_rx_ok also bounds tot to the MTU and to the buffer, which the
     * copy below relies on: out has no capacity parameter (shared
     * contract), so tot must never exceed ETH_FRAME_MAX-ETH_HDR_LEN. */
    if (!ip_rx_ok(f, len))
        return -1;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    tot = (uint16_t)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
    /* The whole ICMP header must fit inside the IP datagram (tot), not
     * merely inside the possibly padded buffer (len). */
    if ((unsigned)tot < ihl + ICMP_HDR_MIN)
        return -1;
    if (f[off] != ICMP_ECHO_REQUEST)
        return -1;
    if (stack_ip_at(f, ETH_HDR_LEN + 16) != (uint32_t)NET_IP_SELF)
        return -1;
    /* Verify the ICMP checksum before answering (RFC 792 checksum field;
     * a message whose checksum fails is discarded, never replied to). */
    if (net_icmp_checksum(f + off, (unsigned)((unsigned long)tot - (unsigned long)ihl)) != 0)
        return -1;
    for (i = 0; i < (unsigned)(ETH_HDR_LEN + tot); i++)
        out[i] = f[i];
    for (i = 0; i < 6u; i++)
    {
        m[i] = out[i];
        out[i] = out[6 + i];
        out[6 + i] = m[i];
    }
    for (i = 0; i < 4u; i++)
    {
        m[i] = out[ETH_HDR_LEN + 12 + i];
        out[ETH_HDR_LEN + 12 + i] = out[ETH_HDR_LEN + 16 + i];
        out[ETH_HDR_LEN + 16 + i] = m[i];
    }
    out[off] = ICMP_ECHO_REPLY;
    /* The reply is a fresh datagram: TTL resets to the default instead of
     * echoing the request's (possibly near-expiry) TTL. */
    out[ETH_HDR_LEN + IP_OFF_TTL] = (uint8_t)IP_TTL_DEFAULT;
    out[ETH_HDR_LEN + 10] = 0u;
    out[ETH_HDR_LEN + 11] = 0u;
    ck = net_ip_checksum(out + ETH_HDR_LEN, ihl);
    out[ETH_HDR_LEN + 10] = (uint8_t)(ck >> 8);
    out[ETH_HDR_LEN + 11] = (uint8_t)(ck & 0xFFu);
    out[off + 2] = 0u;
    out[off + 3] = 0u;
    ck = net_icmp_checksum(out + off, (unsigned)((unsigned long)tot - (unsigned long)ihl));
    out[off + 2] = (uint8_t)(ck >> 8);
    out[off + 3] = (uint8_t)(ck & 0xFFu);
    *outlen = (unsigned long)ETH_HDR_LEN + (unsigned long)tot;
    return 0;
}

#endif /* STACK_ICMP_H */
