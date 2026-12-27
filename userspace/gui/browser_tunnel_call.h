/*
 * browser_tunnel_call.h - net-service request/reply round trip.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_CALL_H
#define GUI_BROWSER_TUNNEL_CALL_H

/* One request/reply round trip to the net service. A message from anyone
 * else is handed to `foreign`. */
static int br_net_call(br_net_t *net, uint64_t tag, uint64_t a, uint64_t b, uint64_t c, uint64_t *rtag, uint64_t *w1,
                       uint64_t *w2)
{
    uint64_t out[4];
    uint64_t in[4];
    unsigned long sender;
    unsigned long spins;
    long rc;

    out[0] = tag;
    out[1] = a;
    out[2] = b;
    out[3] = c;
    if (u_send((unsigned long)net->net_tid, out, 4u) < 0)
        return -1;
    for (spins = 0; spins < 4096UL; spins++) /* bound: 4096 */
    {
        rc = u_recv((unsigned long)net->self_tid, in, 4u, &sender, NULL, NULL);
        if (rc < 0)
            return -1;
        if (sender != (unsigned long)net->net_tid)
        {
            if (net->foreign && net->foreign(net->ctx, in, rc, sender))
                continue;
            continue; /* dropped, wait for the real reply */
        }
        if (rc < 1)
            return -1;
        if (rtag)
            *rtag = in[0];
        if (w1)
            *w1 = rc > 1 ? in[1] : 0;
        if (w2)
            *w2 = rc > 2 ? in[2] : 0;
        return 0;
    }
    return -1;
}

#endif /* GUI_BROWSER_TUNNEL_CALL_H */
