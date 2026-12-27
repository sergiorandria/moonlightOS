/*
 * browser_tunnel_recv.h - receive segment, ring refill and exact reads.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_RECV_H
#define GUI_BROWSER_TUNNEL_RECV_H

/* One blocking receive. 1 = bytes copied, 0 = timed out, -1 = transport
 * error. S_RECV parks a net-side waiter (no poll loop), so a slow host
 * fetch or the peer's delayed ACK never loses a race against a busy loop;
 * S_TIMEOUT answers once the wait budget expires. */
static int br_net_recv_seg(br_net_t *net, uint8_t *dst, unsigned long cap, unsigned long *got)
{
    volatile uint8_t *va = 0;
    unsigned long vpn;
    uint64_t tag = 0, len = 0, slot = 0;
    unsigned long i;

    if (br_net_call(net, BR_S_RECV, br_sock, (uint64_t)BR_RECV_TICKS, 0, &tag, &len, &slot) != 0)
        return -1;
    if (tag == (uint64_t)BR_S_TIMEOUT || tag == (uint64_t)BR_S_EMPTY)
        return 0;
    if (tag != (uint64_t)BR_S_DATA || len == 0)
        return -1;
    if (len > cap || slot >= 64u)
        return -1;
    vpn = br_tunnel_scratch(&va);
    if (vpn == 0 || !va)
        return -1;
    if (u_invoke(V2_INV_MAP, (long)slot, (long)vpn, 0) != 0)
        return -1;
    for (i = 0; i < len; i++) /* bound: cap */
        dst[i] = va[i];
    (void)u_invoke(V2_INV_UNMAP, (long)vpn, 0, 0);
    (void)u_invoke(V2_INV_PT_FREE, (long)slot, 0, 0);
    *got = len;
    return 1;
}

static int br_rx_fill(br_net_t *net)
{
    unsigned long got = 0;
    int rc;

    if (br_rx_off > 0)
    {
        unsigned long i, n = (unsigned long)(br_rx_len - br_rx_off);
        for (i = 0; i < n; i++) /* bound: sizeof(br_rx) */
            br_rx[i] = br_rx[br_rx_off + i];
        br_rx_len = (uint16_t)n;
        br_rx_off = 0;
    }
    if (br_rx_len >= sizeof(br_rx))
        return -1;
    rc = br_net_recv_seg(net, br_rx + br_rx_len, sizeof(br_rx) - br_rx_len, &got);
    if (rc == 1)
    {
        if (got > 0xFFFFu - br_rx_len)
            return -1;
        br_rx_len = (uint16_t)(br_rx_len + got);
    }
    return rc;
}

static int br_read_exact(br_net_t *net, uint8_t *dst, unsigned long n)
{
    unsigned long i = 0;
    int timeouts = 0;
    while (i < n) /* bound: caller's frame length */
    {
        if (br_rx_off == br_rx_len)
        {
            int rc;
            br_rx_off = 0;
            br_rx_len = 0;
            do
            {
                rc = br_rx_fill(net);
                if (rc == 0 && ++timeouts > BR_RECV_TRIES)
                    return -1; /* host silent for the whole wait budget */
            } while (rc == 0);
            if (rc < 0)
                return -1;
            timeouts = 0;
        }
        dst[i++] = br_rx[br_rx_off++];
    }
    return 0;
}

#endif /* GUI_BROWSER_TUNNEL_RECV_H */
