/*
 * tcp_park.h - parked pure ACK builder.
 *
 * Verbatim split from tcp.h; included only by that header. Not
 * standalone: shares protocol constants, parsers and the TCB model
 * defined in earlier unity headers.
 */
#ifndef TCP_PARK_H
#define TCP_PARK_H

/* SYN_SENT input: RST aborts to CLOSED; matching SYN-ACK advances to
 * ESTABLISHED with a pure ACK in out (returns 1). ESTABLISHED input: a
 * peer FIN enters CLOSE_WAIT (RFC 793 section 3.5 passive close) with a
 * pure ACK in out (returns 1); the FIN consumes rcv_nxt + 1 and is never
 * queued as data, so bytes queued before the FIN stay deliverable. Strict
 * in-order: only a FIN with seq + plen == rcv_nxt closes; an off-window FIN
 * drops with ESTABLISHED held (no state change, no reply), so a spoofed
 * FIN cannot tear the connection down or solicit a wrong ACK. Out of
 * A piggyback FIN's payload is queued by stack.c (rcv advances past
 * it) before this call; the entry adds exactly 1 more for the FIN. The retry budget is
 * untouched (an outstanding segment stays armed under the single-flight
 * poll). FIN_WAIT input: the peer's ACK covering our FIN
 * (ack == snd_nxt: FIN consumed one sequence
 * number at build) or any peer FIN (including an early FIN-ACK sent
 * before our FIN was ACKed: simultaneous close) completes the close
 * exactly once to TIME_WAIT (RFC 793 section 3.5 linger: retry_deadline
 * = now + NET_TCP_TIME_WAIT_TICKS, retry disarmed, no reply parked);
 * the sock seam holds the waiter armed across entry (the loop wakes it
 * once, Task 3). Anything else in
 * FIN_WAIT (stale ACK, stray data-shaped segment) drops with FIN_WAIT
 * held, so the FIN retry keeps running. No reply frame is ever parked
 * on the FIN_WAIT close: a bare close needs no wire answer, and
 * duplicate peer FINs arriving after the linger (CLOSED) drop at the top. LAST_ACK
 * input closes exactly once on the covering ACK of our FIN
 * (ack == snd_nxt) to TIME_WAIT (same linger stamp as the FIN_WAIT
 * leg); a duplicate peer FIN parks a re-ACK and holds
 * LAST_ACK (Task 3 ruling, detailed below); a stale ACK holds LAST_ACK
 * with the FIN retry untouched. TIME_WAIT input holds (drops with no
 * reply: duplicate-ACK replies are Task 2). RST at any live state
 * (RFC 793 section 3.5: the FIN_WAIT active-close leg included) aborts
 * to CLOSED and zeroes the retry state (RST skips the linger); the
 * sock seam disarms the
 * waiter. ESTABLISHED non-FIN input
 * drops here: stream RX lives in stack.c. CLOSED input drops.
 *
 * Passive-close duplicates (Task 3 ruling, RFC 793 section 3.5): a
 * retransmitted peer FIN in CLOSE_WAIT or LAST_ACK (seq == rcv_nxt - 1:
 * the entry already consumed one sequence number) parks a pure re-ACK
 * (returns 1, byte-identical to the entry ACK via tcp_park_ack) and holds
 * state -- never a second close. A premature close would drop the
 * duplicate-ACK obligation and (in LAST_ACK) disarm the FIN retry the
 * close still needs; holding keeps the retry alive, so a combined FIN +
 * covering ACK still converges via the retry's plain ACK. Anything else
 * in CLOSE_WAIT/LAST_ACK (stale ACK, stray data-shaped segment,
 * off-window FIN) drops with the state held. */
static inline void tcp_park_ack(const struct net_tcp_conn *c, const uint8_t *f, uint32_t sip, uint8_t *out,
                                unsigned long *outlen)
{
    unsigned i;
    uint16_t ck;
    unsigned long total = (unsigned long)ETH_HDR_LEN + 20u + (unsigned long)TCP_HDR_MIN;
    for (i = 0; i < 6u; i++) /* bound: 6 */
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
    out[48] = (uint8_t)(TCP_RX_WINDOW >> 8);
    out[49] = (uint8_t)(TCP_RX_WINDOW & 0xFFu); /* same window as SYN/data/stack ACKs */
    out[50] = 0u;
    out[51] = 0u;
    out[52] = 0u;
    out[53] = 0u;
    ck = net_tcp_checksum((uint32_t)NET_IP_SELF, sip, out + ETH_HDR_LEN + IP_MIN, (unsigned)TCP_HDR_MIN);
    out[50] = (uint8_t)(ck >> 8);
    out[51] = (uint8_t)(ck & 0xFFu);
    *outlen = total;
}

#endif /* TCP_PARK_H */
