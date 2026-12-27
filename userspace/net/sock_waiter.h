/*
 * sock_waiter.h - waiter arm, match and expiry.
 *
 * Verbatim split from sock.c; included only by sock.c (and host tests
 * that include sock.c directly). Not standalone: shares socket/TCB
 * tables and helpers defined in earlier unity headers.
 */
#ifndef SOCK_WAITER_H
#define SOCK_WAITER_H

int net_waiter_arm(int sock_id, unsigned owner, uint64_t now, uint64_t timeout)
{
    if (sock_id < 0 || sock_id >= NET_SOCK_MAX)
        return -1;
    if (!net_socks[sock_id].used)
        return -1;
    if (net_socks[sock_id].owner != owner)
        return -1;
    if (timeout == 0)
        return 1;
    net_waiters[sock_id].armed = 1;
    net_waiters[sock_id].sock_id = sock_id;
    net_waiters[sock_id].owner = owner;
    net_waiters[sock_id].deadline = now + timeout;
    return 0;
}

int net_waiter_match(uint16_t dport, unsigned *owner_out)
{
    unsigned i;
    for (i = 0; i < NET_SOCK_MAX; i++)
    {
        int sid;
        if (!net_waiters[i].armed)
            continue;
        sid = net_waiters[i].sock_id;
        if (sid < 0 || sid >= NET_SOCK_MAX)
            continue;
        if (!net_socks[sid].used)
            continue;
        if (net_socks[sid].port != dport)
            continue;
        if (owner_out)
            *owner_out = net_waiters[i].owner;
        return sid;
    }
    return -1;
}

int net_waiter_match_kind(uint16_t dport, unsigned kind, unsigned *owner_out)
{
    unsigned i;
    if (kind != (unsigned)NET_SOCK_UDP && kind != (unsigned)NET_SOCK_TCP)
        return -1;
    for (i = 0; i < NET_SOCK_MAX; i++) /* bound: 8 */
    {
        int sid;
        if (!net_waiters[i].armed)
            continue;
        sid = net_waiters[i].sock_id;
        if (sid < 0 || sid >= NET_SOCK_MAX)
            continue;
        if (!net_socks[sid].used)
            continue;
        if (net_socks[sid].kind != (uint8_t)kind)
            continue;
        if (net_socks[sid].port != dport)
            continue;
        if (owner_out)
            *owner_out = net_waiters[i].owner;
        return sid;
    }
    return -1;
}

int net_waiter_expire(uint64_t now, int *sock_out, unsigned *owner_out)
{
    unsigned i;
    for (i = 0; i < NET_SOCK_MAX; i++)
    {
        int sid;
        if (!net_waiters[i].armed)
            continue;
        /* Wrap-safe absolute-deadline compare: expired iff now is strictly
         * past deadline in modular arithmetic (timeouts << 2^63). */
        if ((int64_t)(now - net_waiters[i].deadline) < 0)
            continue;
        sid = net_waiters[i].sock_id;
        if (sock_out)
            *sock_out = sid;
        if (owner_out)
            *owner_out = net_waiters[i].owner;
        net_waiters[i].armed = 0;
        net_waiters[i].sock_id = 0;
        net_waiters[i].owner = 0;
        net_waiters[i].deadline = 0;
        return sid;
    }
    return -1;
}

#endif /* SOCK_WAITER_H */
