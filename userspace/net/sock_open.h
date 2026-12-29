/*
 * sock_open.h - socket open, close, demux and ownership checks.
 *
 * Verbatim split from sock.c; included only by sock.c (and host tests
 * that include sock.c directly). Not standalone: shares socket/TCB
 * tables and helpers defined in earlier unity headers.
 */
#ifndef SOCK_OPEN_H
#define SOCK_OPEN_H

int net_sock_open(unsigned kind, uint16_t port, unsigned owner)
{
    unsigned i;
    unsigned used = 0;
    int slot;
    if (kind != NET_SOCK_UDP && kind != NET_SOCK_TCP)
        return -1;
    if (kind == NET_SOCK_TCP)
    {
        /* Table-full guard (additive to fair-share): with 4 concurrent
         * TCP opens every entry is bound, so a 5th fails closed without
         * touching any live entry. Unreachable via fair-share alone
         * (4 sockets max), kept as defense-in-depth. Each entry's
         * TIME_WAIT linger blocks only its own port (the lingering
         * socket keeps the port, so the duplicate-port scan above
         * rejects rebinds of that port until close). */
        for (slot = 0; slot < NET_TCP_MAX; slot++) /* bound: 4 */
        {
            if (net_tcb_sock[slot] < 0)
                break;
        }
        if (slot >= NET_TCP_MAX)
            return -1;
    }
    for (i = 0; i < NET_SOCK_MAX; i++)
    {
        if (!net_socks[i].used)
            continue;
        if (net_socks[i].port == port)
            return -1;
        used++;
    }
    if (used >= NET_SOCK_FAIR_MAX)
        return -1;
    for (i = 0; i < NET_SOCK_MAX; i++)
    {
        if (net_socks[i].used)
            continue;
        net_socks[i].used = 1;
        net_socks[i].kind = (uint8_t)kind;
        net_socks[i].port = port;
        net_socks[i].owner = owner;
        if (kind == NET_SOCK_TCP)
        {
            /* Bind a free entry, CLOSED until the SYN leg arms it. The
             * table-full guard above guarantees a free slot; re-scan
             * and roll back the socket on the unreachable miss. */
            for (slot = 0; slot < NET_TCP_MAX; slot++) /* bound: 4 */
            {
                if (net_tcb_sock[slot] < 0)
                    break;
            }
            if (slot >= NET_TCP_MAX)
            {
                net_socks[i].used = 0;
                net_socks[i].kind = NET_SOCK_NONE;
                net_socks[i].port = 0;
                net_socks[i].owner = 0;
                return -1;
            }
            net_tcb_sock[slot] = (int)i;
            net_tcbs[slot].state = NET_TCP_CLOSED;
            net_tcbs[slot].iss = 0u;
            net_tcbs[slot].irs = 0u;
            net_tcbs[slot].snd_nxt = 0u;
            net_tcbs[slot].snd_una = 0u;
            net_tcbs[slot].rcv_nxt = 0u;
            net_tcbs[slot].snd_wnd = 0u;
            net_tcbs[slot].peer_mss = (uint16_t)TCP_MSS_DEFAULT;
            net_tcbs[slot].timewait_ticks = 0u; /* no linger inherited across slot reuse */
            net_tcbs[slot].lport = port;
            net_tcbs[slot].rport = 0u;
            net_tcbs[slot].rip = 0u;
            net_tcbs[slot].retry_deadline = 0u;
            net_tcbs[slot].retry_count = 0u;
            net_tcbs[slot].seg_sent = 0u;
            net_tcbs[slot].srtt = 0u;
            net_tcbs[slot].rttvar = 0u;
            net_tcbs[slot].rto = 0u;
            net_tcbs[slot].dupacks = 0u;
            net_tcp_tx_len[slot] = 0u;
        }
        return (int)i;
    }
    return -1;
}

int net_sock_close(int id)
{
    int slot;
    if (id < 0 || id >= NET_SOCK_MAX)
        return -1;
    if (!net_socks[id].used)
        return -1;
    slot = tcb_slot_for(id);
    if (slot >= 0)
    {
        /* Release only this socket's entry for the next TCP open, and
         * drop its parked frame so a later rebind starts empty. */
        net_tcb_sock[slot] = -1;
        net_tcbs[slot].state = NET_TCP_CLOSED;
        net_tcbs[slot].retry_deadline = 0u;
        net_tcbs[slot].retry_count = 0u;
        net_tcp_tx_len[slot] = 0u;
    }
    net_socks[id].used = 0;
    net_socks[id].kind = NET_SOCK_NONE;
    net_socks[id].port = 0;
    net_socks[id].owner = 0;
    net_waiter_clear(id);
    return 0;
}

int net_sock_demux(uint16_t dport)
{
    unsigned i;
    for (i = 0; i < NET_SOCK_MAX; i++)
    {
        if (net_socks[i].used && net_socks[i].port == dport)
            return (int)i;
    }
    return -1;
}

int net_sock_owned(long id, unsigned long owner)
{
    if (id < 0 || id >= (long)NET_SOCK_MAX)
        return 0;
    if (!net_socks[id].used)
        return 0;
    return net_socks[id].owner == owner;
}

#endif /* SOCK_OPEN_H */
