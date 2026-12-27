/*
 * shell_http_drain.h - granted-frame drain and header stripping.
 *
 * Verbatim split from shell_http.h; included only by shell_http.h in
 * the shell single-TU build. Not standalone: shares client state and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_HTTP_DRAIN_H
#define SHELL_HTTP_DRAIN_H

/* Drain one S_DATA reply: MAP the granted frame at the slot the announcement
 * named, print exactly the announced length (or append it to the `-o` file),
 * UNMAP, PT_FREE. Returns bytes consumed, or -1. The frame behind the grant is
 * a whole page, so the announced length is the only safe bound - an unbounded
 * read would print stale bytes from the previous segment. */
static SH_NOINLINE long sh_http_drain(unsigned long want, unsigned long slot, int out_idx)
{
    volatile uint8_t *va = 0;
    unsigned long vpn;
    unsigned long i;

    vpn = sh_http_scratch(&va);
    if (vpn == 0 || !va || want == 0)
        return -1;
    if (want > (unsigned long)SH_HTTP_MAX_BODY)
        want = (unsigned long)SH_HTTP_MAX_BODY;
    if (slot >= 64UL || sh_http_invoke(MOONLIGHT_INV_MAP, (long)slot, (long)vpn, 0) != 0)
        return -1;
    for (i = 0; i < want; i++) /* bound: SH_HTTP_MAX_BODY */
    {
        if (out_idx < 0)
        {
            sh_putc((char)va[i]);
            continue;
        }
        if (sh_http_skip_hdr)
        {
            sh_http_hdr_win = (sh_http_hdr_win << 8) | (unsigned long)va[i];
            /* Compare only the window's low bytes: the accumulator keeps
             * shifting, so a whole-value compare never matches after the
             * first few header bytes. */
            if ((sh_http_hdr_win & 0xFFFFUL) == 0x0A0AUL ||
                (sh_http_hdr_win & 0xFFFFFFFFUL) == 0x0D0A0D0AUL)
                sh_http_skip_hdr = 0;
            continue;
        }
        /* Append one body byte: the VFS file is the write buffer, so no
         * response-sized buffer ever occupies the user window. */
        {
            const char c = (const char)va[i];
            (void)vfs_write_file(out_idx, &c, 1, 1);
        }
    }
    (void)sh_http_invoke(MOONLIGHT_INV_UNMAP, (long)vpn, 0, 0);
    /* Owner-local release: the net service keeps its own cap to this reply
     * frame and re-grants it for every later S_DATA. A system-wide REVOKE
     * here would clear net's cap too and break every segment after the
     * first (this is why multi-segment bodies used to stall). */
    (void)sh_http_invoke(MOONLIGHT_INV_PT_FREE, (long)slot, 0, 0);
    return (long)want;
}

#endif /* SHELL_HTTP_DRAIN_H */
