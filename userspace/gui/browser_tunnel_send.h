/*
 * browser_tunnel_send.h - routing phase and granted payload send.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_SEND_H
#define GUI_BROWSER_TUNNEL_SEND_H

/* S_SEND routing phase + a granted T_FWD payload, the same two-step the
 * shell's wget uses. */
static int br_net_put(br_net_t *net, const uint8_t *pay, unsigned long len)
{
    volatile uint8_t *va = 0;
    unsigned long vpn;
    long slot, dst_slot;
    unsigned long i;
    uint64_t tag = 0, w1 = 0;

    if (!pay || len < 1u || len > (unsigned long)BR_CT_MAX + 20u)
        return -1;
    if (br_net_call(net, BR_S_SEND, br_sock, BR_PROXY_IP, BR_PROXY_PORT, &tag, &w1, NULL) != 0 ||
        tag != (uint64_t)BR_S_OK)
        return -1;
    vpn = br_tunnel_scratch(&va);
    if (vpn == 0 || !va)
        return -1;
    slot = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    if (slot < 0)
        return -1;
    if (u_invoke(V2_INV_MAP, slot, (long)vpn, 0) != 0)
    {
        (void)u_invoke(V2_INV_PT_FREE, slot, 0, 0);
        return -1;
    }
    for (i = 0; i < len; i++) /* bound: BR_CT_MAX + 20 */
        va[i] = pay[i];
    (void)u_invoke(V2_INV_UNMAP, (long)vpn, 0, 0);
    dst_slot = u_invoke(V2_INV_GRANT, slot, (long)net->net_tid, (long)V2_GRANT_ANY);
    if (dst_slot < 0)
    {
        (void)u_invoke(V2_INV_PT_FREE, slot, 0, 0);
        return -1;
    }
    tag = 0;
    if (br_net_call(net, BR_T_FWD, (uint64_t)dst_slot, (uint64_t)len, qube_fnv1a(pay, len), &tag, &w1, NULL) != 0 ||
        tag != (uint64_t)BR_S_OK)
    {
        (void)u_invoke(V2_INV_PT_FREE, slot, 0, 0);
        return -1;
    }
    (void)u_invoke(V2_INV_PT_FREE, slot, 0, 0);
    return 0;
}

#endif /* GUI_BROWSER_TUNNEL_SEND_H */
