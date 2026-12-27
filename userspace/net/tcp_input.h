/*
 * tcp_input.h - clock-threaded TCP handshake, data and close input.
 *
 * Verbatim split from tcp.h; included only by that header. Not
 * standalone: shares protocol constants, parsers and the TCB model
 * defined in earlier unity headers.
 */
#ifndef TCP_INPUT_H
#define TCP_INPUT_H

/* Clock-threading input: now stamps the TIME_WAIT linger (now +
 * NET_TCP_TIME_WAIT_TICKS) on both graceful completions. The legacy
 * net_tcp_input wrapper below passes now = 0 (test-pinned baseline);
 * the loop passes u_rdtime() once it migrates (Task 2). */
static inline int net_tcp_input_at(struct net_tcp_conn *c, const uint8_t *f, unsigned long len, uint8_t *out,
                                   unsigned long *outlen, uint64_t now)
{
    unsigned ihl, off, i, seglen;
    uint32_t sip, seq, ack;
    unsigned flags;
    uint16_t ck;
    unsigned long total;
    if (!c || !f || !out || !outlen)
        return -1;
    if (c->state == NET_TCP_CLOSED)
        return 0;
    if (!tcp_hdr_ok(f, len))
        return 0;
    ihl = ip_ihl_bytes(f, len);
    off = ETH_HDR_LEN + ihl;
    sip = (uint32_t)(((uint32_t)f[ETH_HDR_LEN + 12] << 24) | ((uint32_t)f[ETH_HDR_LEN + 13] << 16) |
                     ((uint32_t)f[ETH_HDR_LEN + 14] << 8) | (uint32_t)f[ETH_HDR_LEN + 15]);
    if (sip != c->rip)
        return 0;
    if (f[off] != (uint8_t)(c->rport >> 8) || f[off + 1] != (uint8_t)c->rport)
        return 0;
    if (f[off + 2] != (uint8_t)(c->lport >> 8) || f[off + 3] != (uint8_t)c->lport)
        return 0;
    if (net_ip_checksum(f + ETH_HDR_LEN, ihl) != 0)
        return 0;
    seglen = tcp_seg_len(f, len);
    if (!seglen || net_tcp_checksum(sip, (uint32_t)NET_IP_SELF, f + off, seglen) != 0)
        return 0;
    flags = (unsigned)f[off + 13];
    if (flags & (unsigned)TCP_RST)
    {
        c->state = NET_TCP_CLOSED;
        c->retry_deadline = 0u;
        c->retry_count = 0u;
        return 0;
    }
    if (c->state == NET_TCP_FIN_WAIT)
    {
        /* Active-close completion (RFC 793 section 3.5 FIN-WAIT-1/2):
         * ack parses like the SYN_SENT leg below (same offsets). */
        ack = (uint32_t)(((uint32_t)f[off + 8] << 24) | ((uint32_t)f[off + 9] << 16) | ((uint32_t)f[off + 10] << 8) |
                         (uint32_t)f[off + 11]);
        if (((flags & (unsigned)TCP_ACK) && ack == c->snd_nxt) || (flags & (unsigned)TCP_FIN))
        {
            c->state = NET_TCP_TIME_WAIT;
            c->retry_deadline = now + (c->timewait_ticks ? c->timewait_ticks : NET_TCP_TIME_WAIT_TICKS);
            c->retry_count = 0u;
        }
        return 0;
    }
    if (c->state == NET_TCP_CLOSE_WAIT)
    {
        /* Passive-close duplicate FIN (Task 3 ruling, detailed above):
         * the retransmit carries the consumed sequence number, so only
         * seq == rcv_nxt - 1 re-ACKs (returns 1) with CLOSE_WAIT held;
         * anything else (stray data-shaped segment, off-window FIN) drops
         * with CLOSE_WAIT held, so the app's S_CLOSE still owns our FIN.
         * No reply frame is ever parked on a drop. */
        if (!(flags & (unsigned)TCP_FIN))
            return 0;
        seq = (uint32_t)(((uint32_t)f[off + 4] << 24) | ((uint32_t)f[off + 5] << 16) | ((uint32_t)f[off + 6] << 8) |
                         (uint32_t)f[off + 7]);
        if (seq != c->rcv_nxt - 1u)
            return 0;
        tcp_park_ack(c, f, sip, out, outlen);
        return 1;
    }
    if (c->state == NET_TCP_LAST_ACK)
    {
        /* Passive-close completion (RFC 793 section 3.5 LAST-ACK): the
         * peer ACK covering our FIN (ack == snd_nxt: FIN consumed one
         * sequence number at build, same as the FIN_WAIT leg) closes
         * exactly once to TIME_WAIT (linger: retry_deadline = now +
         * NET_TCP_TIME_WAIT_TICKS, retry disarmed, no reply frame); the
         * sock seam holds the waiter armed across entry (the loop wakes
         * it once, Task 3). A duplicate
         * peer FIN (Task 3 ruling) parks a re-ACK (returns 1) and holds
         * LAST_ACK with the FIN retry untouched -- a premature close
         * would drop the duplicate-ACK obligation. A duplicate FIN whose
         * ACK covers our FIN additionally closes at once (the re-ACK is
         * still parked: the peer missed our ACK of its FIN). Anything else
         * (stale ACK, stray data-shaped segment, off-window FIN) drops with
         * LAST_ACK held, so the FIN retry keeps running. No reply frame
         * is ever parked on the close: a bare close needs no wire answer. */
        ack = (uint32_t)(((uint32_t)f[off + 8] << 24) | ((uint32_t)f[off + 9] << 16) | ((uint32_t)f[off + 10] << 8) |
                         (uint32_t)f[off + 11]);
        if (flags & (unsigned)TCP_FIN)
        {
            seq = (uint32_t)(((uint32_t)f[off + 4] << 24) | ((uint32_t)f[off + 5] << 16) | ((uint32_t)f[off + 6] << 8) |
                             (uint32_t)f[off + 7]);
            if (seq != c->rcv_nxt - 1u)
                return 0;
            tcp_park_ack(c, f, sip, out, outlen);
            if ((flags & (unsigned)TCP_ACK) && ack == c->snd_nxt)
            {
                c->state = NET_TCP_TIME_WAIT;
                c->retry_deadline = now + (c->timewait_ticks ? c->timewait_ticks : NET_TCP_TIME_WAIT_TICKS);
                c->retry_count = 0u;
            }
            return 1;
        }
        if ((flags & (unsigned)TCP_ACK) && ack == c->snd_nxt)
        {
            c->state = NET_TCP_TIME_WAIT;
            c->retry_deadline = now + (c->timewait_ticks ? c->timewait_ticks : NET_TCP_TIME_WAIT_TICKS);
            c->retry_count = 0u;
        }
        return 0;
    }
    if (c->state == NET_TCP_TIME_WAIT)
    {
        /* Linger hold (Task 1 slice): never re-close, never re-arm.
         * Duplicate-ACK replies land here in Task 2; until then drop
         * with TIME_WAIT held. */
        return 0;
    }
    if (c->state == NET_TCP_ESTABLISHED && (flags & (unsigned)TCP_FIN))
    {
        /* Passive-close entry (RFC 793 section 3.5): a FIN whose bytes
         * end exactly at rcv_nxt (seq + plen == rcv_nxt, same offsets as
         * the SYN_SENT leg) is consumed (rcv_nxt + 1 for the FIN) and
         * ACKed at once with a pure ACK in out (returns 1). Header-only
         * FINs satisfy this with plen == 0; a piggyback FIN's payload was
         * queued by stack.c just before this call (rcv already advanced
         * past it), so the same expression covers both with no double
         * accounting. Anything else (off-window, duplicate, oversize)
         * drops with ESTABLISHED held: no state change, no reply,
         * nothing parked. */
        {
            unsigned tdoff = (unsigned)(f[off + 12] >> 4) * 4u;
            unsigned long ttot =
                (unsigned long)(((unsigned)f[ETH_HDR_LEN + 2] << 8) | (unsigned)f[ETH_HDR_LEN + 3]);
            unsigned long tpl = ttot >= (unsigned long)ihl + (unsigned long)tdoff
                                    ? ttot - (unsigned long)ihl - (unsigned long)tdoff
                                    : 0ul;
            seq = (uint32_t)(((uint32_t)f[off + 4] << 24) | ((uint32_t)f[off + 5] << 16) |
                             ((uint32_t)f[off + 6] << 8) | (uint32_t)f[off + 7]);
            if (tpl > (unsigned long)TCP_RX_SEG_MAX || seq + (uint32_t)tpl != c->rcv_nxt)
                return 0;
        }
        c->rcv_nxt += 1u;
        c->state = NET_TCP_CLOSE_WAIT;
        tcp_park_ack(c, f, sip, out, outlen);
        return 1;
    }
    if (c->state != NET_TCP_SYN_SENT)
        return 0;
    if (!(flags & (unsigned)TCP_SYN) || !(flags & (unsigned)TCP_ACK))
        return 0;
    seq = (uint32_t)(((uint32_t)f[off + 4] << 24) | ((uint32_t)f[off + 5] << 16) | ((uint32_t)f[off + 6] << 8) |
                     (uint32_t)f[off + 7]);
    ack = (uint32_t)(((uint32_t)f[off + 8] << 24) | ((uint32_t)f[off + 9] << 16) | ((uint32_t)f[off + 10] << 8) |
                     (uint32_t)f[off + 11]);
    if (ack != c->snd_nxt)
        return 0;
    c->irs = seq;
    c->rcv_nxt = seq + 1u;
    c->state = NET_TCP_ESTABLISHED;
    total = (unsigned long)ETH_HDR_LEN + 20u + (unsigned long)TCP_HDR_MIN;
    for (i = 0; i < 6u; i++)
    {
        out[i] = f[6 + i];
        out[6 + i] = NET_MAC_SELF[i];
    }
    out[12] = 0x08u;
    out[13] = 0x00u;
    out[14] = 0x45u;
    out[15] = 0x00u;
    out[16] = 0u;
    out[17] = 40u;
    out[18] = 0x12u;
    out[19] = 0x34u;
    out[20] = 0x40u;
    out[21] = 0x00u;
    out[22] = 64u;
    out[23] = IP_PROTO_TCP;
    out[24] = 0u;
    out[25] = 0u;
    out[26] = (uint8_t)(NET_IP_SELF >> 24);
    out[27] = (uint8_t)(NET_IP_SELF >> 16);
    out[28] = (uint8_t)(NET_IP_SELF >> 8);
    out[29] = (uint8_t)NET_IP_SELF;
    out[30] = (uint8_t)(sip >> 24);
    out[31] = (uint8_t)(sip >> 16);
    out[32] = (uint8_t)(sip >> 8);
    out[33] = (uint8_t)sip;
    ck = net_ip_checksum(out + ETH_HDR_LEN, IP_MIN);
    out[24] = (uint8_t)(ck >> 8);
    out[25] = (uint8_t)(ck & 0xFFu);
    out[34] = (uint8_t)(c->lport >> 8);
    out[35] = (uint8_t)c->lport;
    out[36] = (uint8_t)(c->rport >> 8);
    out[37] = (uint8_t)c->rport;
    out[38] = (uint8_t)(c->snd_nxt >> 24);
    out[39] = (uint8_t)(c->snd_nxt >> 16);
    out[40] = (uint8_t)(c->snd_nxt >> 8);
    out[41] = (uint8_t)c->snd_nxt;
    out[42] = (uint8_t)(c->rcv_nxt >> 24);
    out[43] = (uint8_t)(c->rcv_nxt >> 16);
    out[44] = (uint8_t)(c->rcv_nxt >> 8);
    out[45] = (uint8_t)c->rcv_nxt;
    out[46] = (uint8_t)(5u << 4);
    out[47] = (uint8_t)TCP_ACK;
    out[48] = 0x08u;
    out[49] = 0x00u;
    out[50] = 0u;
    out[51] = 0u;
    out[52] = 0u;
    out[53] = 0u;
    ck = net_tcp_checksum((uint32_t)NET_IP_SELF, sip, out + ETH_HDR_LEN + IP_MIN, (unsigned)TCP_HDR_MIN);
    out[50] = (uint8_t)(ck >> 8);
    out[51] = (uint8_t)(ck & 0xFFu);
    *outlen = total;
    return 1;
}

#endif /* TCP_INPUT_H */
