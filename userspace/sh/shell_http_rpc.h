/*
 * shell_http_rpc.h - round-trip call, scratch mapping and payload grant.
 *
 * Verbatim split from shell_http.h; included only by shell_http.h in
 * the shell single-TU build. Not standalone: shares client state and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_HTTP_RPC_H
#define SHELL_HTTP_RPC_H

/* One request/reply round trip against the net service. `tag` plus THREE
 * argument words go out (the socket RPC carries four-word messages: the T_FWD
 * payload hash lives in word 3, so two arguments are not enough); the reply tag
 * comes back in *rtag with w1 in *w1. Returns 0 when a reply from the net
 * service arrived, -1 on a transport failure (reason in sh_http_rc). Foreign
 * traffic on our endpoint is skipped exactly like shell_net.h, so a shared
 * endpoint can never mis-attribute a reply. */
static SH_NOINLINE int sh_http_call(uint64_t tag, uint64_t a, uint64_t b, uint64_t c, uint64_t *rtag, uint64_t *w1)
{
    moonlight_msg_t m;
    moonlight_msg_t r;
    unsigned long spins;
    int rc;

    m = (moonlight_msg_t){0};
    m.length = 4;
    m.words[0] = tag;
    m.words[1] = a;
    m.words[2] = b;
    m.words[3] = c;
    rc = sh_http_send(SH_NET_TID, &m);
    if (rc < 0)
    {
        sh_http_rc = rc;
        return -1;
    }
    for (spins = 0; spins < 4096UL; spins++) /* bound: 4096 */
    {
        rc = sh_http_recv(SH_HTTP_EP, &r);
        if (rc < 0)
        {
            sh_http_rc = rc;
            return -1;
        }
        if (r.sender_tcb != SH_NET_TID)
            continue; /* another service's traffic on our endpoint */
        if (r.length < 1)
        {
            sh_http_rc = -100;
            return -1;
        }
        if (rtag)
            *rtag = r.words[0];
        if (w1)
            *w1 = r.length > 1 ? r.words[1] : 0;
        sh_http_reply2 = r.length > 2 ? r.words[2] : 0;
        sh_http_rc = 0;
        return 0;
    }
    sh_http_rc = -102; /* only foreign replies within the bound */
    return -1;
}

/* First free vpn above the linked image, and the VA that maps it. Fails closed
 * (returns 0) when the image has grown into the last usable page. */
static SH_NOINLINE unsigned long sh_http_scratch(volatile uint8_t **va_out)
{
#if !defined(__riscv)
    (void)va_out;
    return 0;
#else
    extern uint8_t _v2_end[];
    unsigned long end = (unsigned long)_v2_end;
    unsigned long vpn = (end - SH_HTTP_USER_VA + 4095UL) / 4096UL;

    if (end <= SH_HTTP_USER_VA || vpn >= (unsigned long)SH_HTTP_VPN_SLOTS)
        return 0;
    if (va_out)
        *va_out = (volatile uint8_t *)(SH_HTTP_USER_VA + vpn * 4096UL);
    return vpn;
#endif
}

/* Stage a payload into a fresh frame and hand it to the net service, then
 * announce it as T_FWD with the FNV-1a of the bytes. The kernel picks net's
 * destination slot (GRANT_ANY) and the announcement carries it; our own cap is
 * PT_FREEd on every path so a leaked slot can never starve the next transfer.
 * Returns 0 when net answered S_OK. */
static SH_NOINLINE int sh_http_put(const uint8_t *pay, unsigned long len, uint64_t *rtag, uint64_t *w1)
{
    volatile uint8_t *va = 0;
    unsigned long vpn;
    long slot;
    long dst_slot;
    unsigned long i;
    int rc;

    if (!pay || len < 1 || len > (unsigned long)SH_HTTP_MAX_REQ)
        return -1;
    vpn = sh_http_scratch(&va);
    if (vpn == 0 || !va)
    {
        sh_http_rc = -103; /* image too large for a scratch page */
        return -1;
    }
    slot = sh_http_invoke(MOONLIGHT_INV_PT_ALLOC, 0, 0, 0);
    if (slot < 0)
    {
        sh_http_rc = (int)slot;
        return -1;
    }
    {
        long mrc = sh_http_invoke(MOONLIGHT_INV_MAP, slot, (long)vpn, 0);
        if (mrc != 0)
        {
            sh_http_rc = (int)mrc;
            (void)sh_http_invoke(MOONLIGHT_INV_PT_FREE, slot, 0, 0);
            return -1;
        }
    }
    for (i = 0; i < len; i++) /* bound: SH_HTTP_MAX_REQ */
        va[i] = pay[i];
    (void)sh_http_invoke(MOONLIGHT_INV_UNMAP, (long)vpn, 0, 0);
    dst_slot = sh_http_invoke(MOONLIGHT_INV_GRANT, slot, (long)SH_NET_TID, (long)MOONLIGHT_GRANT_ANY);
    if (dst_slot < 0)
    {
        sh_http_rc = (int)dst_slot;
        (void)sh_http_invoke(MOONLIGHT_INV_PT_FREE, slot, 0, 0);
        return -1;
    }
    *rtag = 0;
    /* Announcement shape: [T_FWD, slot, len, fnv1a] - `slot` is the index the
     * kernel just handed to net, and the hash is word 3, which the server
     * recomputes over the mapped payload before accepting it. */
    rc = sh_http_call(SH_HTTP_T_FWD, (uint64_t)dst_slot, (uint64_t)len,
                      qube_fnv1a(pay, len), rtag, w1);
    /* Drop OUR cap: the frame lives on in net's granted copy and returns to
     * the pool when net PT_FREEs its side. PT_FREE (not REVOKE) is required
     * here: REVOKE would also clear net's copy and the frame it is about to
     * read from. */
    (void)sh_http_invoke(MOONLIGHT_INV_PT_FREE, slot, 0, 0);
    if (rc != 0 || *rtag != (uint64_t)SH_HTTP_S_OK)
    {
        if (*rtag == (uint64_t)SH_HTTP_S_ERR && *w1 != 0)
            sh_http_rc = (int)*w1;
        return -1;
    }
    return 0;
}

#endif /* SHELL_HTTP_RPC_H */
