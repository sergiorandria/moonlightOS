/*
 * stack_udp_recv.h - UDP queue dequeue, filtering and drop.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_UDP_RECV_H
#define STACK_UDP_RECV_H

static int udp_emit(const struct udp_slot *s, uint8_t *buf, unsigned long cap, uint32_t *src_ip,
                    uint16_t *src_port, int *trunc)
{
    unsigned i;
    unsigned long n;
    if (cap < s->len)
    {
        n = cap;
        if (buf)
        {
            for (i = 0; i < (unsigned)n; i++)
                buf[i] = s->payload[i];
        }
        if (src_ip)
            *src_ip = s->src_ip;
        if (src_port)
            *src_port = s->src_port;
        if (trunc)
            *trunc = 1;
        return -(NET_ERR_TRUNC);
    }
    if (s->len > 0 && !buf)
    {
        if (src_ip)
            *src_ip = s->src_ip;
        if (src_port)
            *src_port = s->src_port;
        if (trunc)
            *trunc = 1;
        return -(NET_ERR_TRUNC);
    }
    if (buf)
    {
        for (i = 0; i < (unsigned)s->len; i++)
            buf[i] = s->payload[i];
    }
    if (src_ip)
        *src_ip = s->src_ip;
    if (src_port)
        *src_port = s->src_port;
    if (trunc)
        *trunc = 0;
    n = s->len;
    return (int)n;
}

int net_udp_recv(uint8_t *buf, unsigned long cap, uint32_t *src_ip, uint16_t *src_port, int *trunc)
{
    struct udp_slot s;
    if (s_qcount == 0)
    {
        if (trunc)
            *trunc = 0;
        return -(NET_ERR_EMPTY);
    }
    udp_slot_copy(&s, &s_q[s_qhead]);
    s_qhead = (s_qhead + 1u) % NET_UDP_QDEPTH;
    s_qcount--;
    return udp_emit(&s, buf, cap, src_ip, src_port, trunc);
}

int net_udp_recv_from(uint16_t dport, uint8_t *buf, unsigned long cap, uint32_t *src_ip,
                      uint16_t *src_port, int *trunc)
{
    unsigned k, j;
    struct udp_slot s;
    for (k = 0; k < s_qcount; k++)
    {
        unsigned idx = (s_qhead + k) % NET_UDP_QDEPTH;
        if (s_q[idx].dst_port != dport)
            continue;
        udp_slot_copy(&s, &s_q[idx]);
        for (j = k; j + 1u < s_qcount; j++)
        {
            unsigned src_idx = (s_qhead + j) % NET_UDP_QDEPTH;
            unsigned dst_idx = (s_qhead + j + 1u) % NET_UDP_QDEPTH;
            udp_slot_copy(&s_q[dst_idx], &s_q[src_idx]);
        }
        s_qcount--;
        return udp_emit(&s, buf, cap, src_ip, src_port, trunc);
    }
    if (trunc)
        *trunc = 0;
    return -(NET_ERR_EMPTY);
}

void net_udp_drop_if(int (*drop)(uint16_t dport))
{
    unsigned rd, wr = 0;
    unsigned total;
    if (!drop)
        return;
    total = s_qcount;
    for (rd = 0; rd < total; rd++)
    {
        unsigned ridx = (s_qhead + rd) % NET_UDP_QDEPTH;
        if (drop(s_q[ridx].dst_port))
            continue;
        if (wr != rd)
            udp_slot_copy(&s_q[(s_qhead + wr) % NET_UDP_QDEPTH], &s_q[ridx]);
        wr++;
    }
    s_qcount = wr;
}

#endif /* STACK_UDP_RECV_H */
