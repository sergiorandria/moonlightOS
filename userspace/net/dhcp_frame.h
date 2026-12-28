/*
 * dhcp_frame.h - broadcast Ethernet, IP and UDP frame builder.
 *
 * Verbatim split from dhcp.c; included only by dhcp.c in each
 * including unity build. Not standalone: shares DHCP constants,
 * lease state and frame helpers from earlier unity headers.
 */
#ifndef NET_DHCP_FRAME_H
#define NET_DHCP_FRAME_H

/* Full frame: bcast eth/IP, sport 68, dport 67, options appended after
 * the 236B header, zero-padded to the 300B floor. */
static int dhcp_frame(const uint8_t *b, const uint8_t *opts, unsigned olen, uint8_t *out,
                      unsigned long *outlen)
{
    unsigned long total;
    unsigned i;
    uint16_t ck;
    unsigned long mlen;
    if (!b || !opts || !out || !outlen || olen > 64u)
        return -1;
    mlen = (unsigned long)DHCP_HDR_LEN + 4u + (unsigned long)olen;
    if (mlen < (unsigned long)DHCP_MIN_MSG)
        mlen = (unsigned long)DHCP_MIN_MSG;
    total = (unsigned long)ETH_HDR_LEN + 20u + 8u + mlen;
    if (total > 1514UL)
        return -1;
    for (i = 0; i < 6u; i++)
    {
        out[i] = 0xFFu;
        out[6 + i] = NET_MAC_SELF[i];
    }
    out[12] = 0x08u;
    out[13] = 0x00u;
    out[14] = 0x45u;
    out[15] = 0x00u;
    out[16] = (uint8_t)((20u + 8u + mlen) >> 8);
    out[17] = (uint8_t)(20u + 8u + mlen);
    out[18] = 0x12u;
    out[19] = 0x34u;
    out[20] = 0x40u;
    out[21] = 0x00u;
    out[22] = 64u;
    out[23] = IP_PROTO_UDP;
    out[24] = 0u;
    out[25] = 0u;
    dhcp_ip_put(out, 26, 0u); /* ciaddr 0: no address yet */
    dhcp_ip_put(out, 30, 0xFFFFFFFFu);
    ck = net_ip_checksum(out + ETH_HDR_LEN, IP_MIN);
    out[24] = (uint8_t)(ck >> 8);
    out[25] = (uint8_t)(ck & 0xFFu);
    out[34] = 0u;
    out[35] = (uint8_t)DHCP_CLIENT_PORT;
    out[36] = 0u;
    out[37] = (uint8_t)DHCP_SERVER_PORT;
    out[38] = (uint8_t)((8u + mlen) >> 8);
    out[39] = (uint8_t)(8u + mlen);
    out[40] = 0u;
    out[41] = 0u;
    for (i = 0; i < (unsigned)DHCP_HDR_LEN; i++)
        out[42 + i] = b[i];
    out[42 + DHCP_HDR_LEN] = (uint8_t)DHCP_COOKIE_0;
    out[42 + DHCP_HDR_LEN + 1u] = (uint8_t)DHCP_COOKIE_1;
    out[42 + DHCP_HDR_LEN + 2u] = (uint8_t)DHCP_COOKIE_2;
    out[42 + DHCP_HDR_LEN + 3u] = (uint8_t)DHCP_COOKIE_3;
    for (i = 0; i < olen; i++)
        out[42 + DHCP_HDR_LEN + 4u + i] = opts[i];
    for (i = (unsigned)DHCP_HDR_LEN + 4u + olen; i < (unsigned)mlen; i++)
        out[42 + i] = 0u;
    /* The checksum covers the UDP HEADER + payload (offset 34), not the BOOTP
     * body at 42: the old start skipped sport/dport/len/cksum and ran 8 bytes
     * past the frame, so every DISCOVER carried an invalid checksum and the
     * server dropped it (boot DHCP always timed out). */
    ck = net_udp_checksum(0u, 0xFFFFFFFFu, out + ETH_HDR_LEN + IP_MIN, (unsigned)(8u + mlen));
    out[40] = (uint8_t)(ck >> 8);
    out[41] = (uint8_t)(ck & 0xFFu);
    *outlen = total;
    return 0;
}

#endif /* NET_DHCP_FRAME_H */
