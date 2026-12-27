/*
 * stack_tcp_recv.h - TCP stream dequeue, drop and parked-ACK readout.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_TCP_RECV_H
#define STACK_TCP_RECV_H

/* Per-socket stream carve: dequeue bytes for dport (FIFO). Same
 * EMPTY/TRUNC contract as net_udp_recv_from. Removal left-compacts the
 * tail over the hole so order is preserved. */
int net_tcp_recv_from(uint16_t dport, uint8_t *buf, unsigned long cap, uint32_t *src_ip,
                      uint16_t *src_port, int *trunc)
{
    unsigned k, j;
    struct tcp_slot s;
    for (k = 0; k < s_tqcount; k++) /* bound: 4 */
    {
        unsigned idx = (s_tqhead + k) % NET_TCP_QDEPTH;
        if (s_tq[idx].dst_port != dport)
            continue;
        tcp_slot_copy(&s, &s_tq[idx]);
        for (j = k; j + 1u < s_tqcount; j++) /* bound: 4 */
        {
            unsigned dst_idx = (s_tqhead + j) % NET_TCP_QDEPTH;
            unsigned src_idx = (s_tqhead + j + 1u) % NET_TCP_QDEPTH;
            tcp_slot_copy(&s_tq[dst_idx], &s_tq[src_idx]);
        }
        s_tqcount--;
        if (cap < s.len)
        {
            unsigned m;
            unsigned long n = cap;
            if (buf)
            {
                for (m = 0; m < (unsigned)n; m++) /* bound: 536 */
                    buf[m] = s.payload[m];
            }
            if (src_ip)
                *src_ip = s.src_ip;
            if (src_port)
                *src_port = s.src_port;
            if (trunc)
                *trunc = 1;
            return -(NET_ERR_TRUNC);
        }
        if (s.len > 0 && !buf)
        {
            if (src_ip)
                *src_ip = s.src_ip;
            if (src_port)
                *src_port = s.src_port;
            if (trunc)
                *trunc = 1;
            return -(NET_ERR_TRUNC);
        }
        if (buf)
        {
            for (j = 0; j < (unsigned)s.len; j++) /* bound: 536 */
                buf[j] = s.payload[j];
        }
        if (src_ip)
            *src_ip = s.src_ip;
        if (src_port)
            *src_port = s.src_port;
        if (trunc)
            *trunc = 0;
        return (int)s.len;
    }
    if (trunc)
        *trunc = 0;
    return -(NET_ERR_EMPTY);
}

/* Drop queued stream bytes selected by the predicate (S_CLOSE drain). */
void net_tcp_drop_if(int (*drop)(uint16_t dport))
{
    unsigned rd, wr = 0;
    unsigned total;
    if (!drop)
        return;
    total = s_tqcount;
    for (rd = 0; rd < total; rd++) /* bound: 4 */
    {
        unsigned ridx = (s_tqhead + rd) % NET_TCP_QDEPTH;
        if (drop(s_tq[ridx].dst_port))
            continue;
        if (wr != rd)
            tcp_slot_copy(&s_tq[(s_tqhead + wr) % NET_TCP_QDEPTH], &s_tq[ridx]);
        wr++;
    }
    s_tqcount = wr;
}

/* Legacy global readout removed: use net_tcp_ack_tx_for/clear_for. */

/* Per-dport parked-ACK readout (back-to-back arrivals for different ports
 * must not clobber each other). Returns frame bytes + len, or 0/0. */
const uint8_t *net_tcp_ack_tx_for(uint16_t dport, unsigned long *len_out)
{
    unsigned i;
    for (i = 0; i < NET_TCP_ACK_SLOTS; i++) /* bound: 4 */
    {
        if (s_tack[i].used && s_tack[i].dport == dport)
        {
            if (len_out)
                *len_out = s_tack[i].len;
            return s_tack[i].frame;
        }
    }
    if (len_out)
        *len_out = 0;
    return 0;
}

/* Release one port's parked ACK without transmitting. */
void net_tcp_ack_clear_for(uint16_t dport)
{
    unsigned i;
    for (i = 0; i < NET_TCP_ACK_SLOTS; i++) /* bound: 4 */
    {
        if (s_tack[i].used && s_tack[i].dport == dport)
            s_tack[i].used = 0;
    }
}

#endif /* STACK_TCP_RECV_H */
