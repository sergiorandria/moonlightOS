/*
 * browser_tunnel_fetch.h - encrypted fetch exchange state machine.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_FETCH_H
#define GUI_BROWSER_TUNNEL_FETCH_H

/* Exchange the current s->url for a page. 0 on success, negative stage on a
 * transport failure; the stage is kept in s->status_code for the UI and a
 * failed connect also keeps the net service's reason in s->err_rc. */
static int br_tunnel_fetch(br_net_t *net, br_state *s)
{
    uint8_t nonce[12];
    uint8_t tag[16];
    uint8_t hdr[4];
    uint64_t rtag = 0, w1 = 0, w2 = 0;
    uint32_t rctr = 0x80000001u;
    unsigned long total = 0;
    unsigned long i;
    int stage = 0, failed = 0, err_page = 0, started = 0;

    s->status = 1;
    s->status_code = 0;
    s->err_rc = 0;
    br_rx_off = 0;
    br_rx_len = 0;

    {
        uint16_t lport = (uint16_t)((uint32_t)BR_LOCAL_PORT + (uint32_t)(br_port_seq % BR_PORT_SPAN));
        br_port_seq++;
        if (br_net_call(net, BR_S_OPEN, 2u, lport, 0, &rtag, &w1, &w2) != 0 || rtag != (uint64_t)BR_S_OK)
        {
            stage = 1;
            goto fail;
        }
    }
    br_sock = (uint32_t)w1;
    w1 = 0; /* no reply must not leave the socket id looking like a reason */
    if (br_net_call(net, BR_S_CONNECT, br_sock, BR_PROXY_IP, BR_PROXY_PORT, &rtag, &w1, NULL) != 0 ||
        rtag != (uint64_t)BR_S_OK)
    {
        /* Word 1 is the negated net rc: 1 no route, 2 SYN send, 3 timeout,
         * 4 peer refused. Name it instead of reporting only the stage. */
        s->err_rc = (uint16_t)w1;
        stage = 2;
        goto close;
    }
    if (br_read_exact(net, br_salt, sizeof(br_salt)) != 0)
    {
        stage = 3;
        goto close;
    }

    /* Request frame: nonce = salt || 1, AD = MLOS-REQ1. */
    for (i = 0; i < (unsigned long)s->url_len; i++) /* bound: BR_MAX_URL */
        br_pt[i] = (uint8_t)s->url[i];
    br_nonce(br_salt, nonce, 1u);
    if (aead_seal(br_psk, nonce, br_ad_req, sizeof(br_ad_req), br_pt, (unsigned long)s->url_len, br_ct, tag) != 0)
    {
        stage = 4;
        goto close;
    }
    br_put_be32(br_frame, (uint32_t)s->url_len);
    for (i = 0; i < (unsigned long)s->url_len; i++) /* bound: BR_MAX_URL */
        br_frame[4u + i] = br_ct[i];
    for (i = 0; i < sizeof(tag); i++) /* bound: 16 */
        br_frame[4u + (unsigned long)s->url_len + i] = tag[i];
    if (br_net_put(net, br_frame, 4u + (unsigned long)s->url_len + sizeof(tag)) != 0)
    {
        stage = 5;
        goto close;
    }

    /* Response frames until the proxy's empty terminator. */
    for (;;)
    {
        if (br_read_exact(net, hdr, 4u) != 0)
        {
            stage = 6;
            failed = 1;
            break;
        }
        {
            uint32_t ctlen = br_be32(hdr);
            if (ctlen > (uint32_t)BR_CT_MAX)
            {
                stage = 7;
                failed = 1;
                break;
            }
            if (br_read_exact(net, br_frame, (unsigned long)ctlen + 16u) != 0)
            {
                stage = 8;
                failed = 1;
                break;
            }
            br_nonce(br_salt, nonce, rctr);
            if (aead_open(br_psk, nonce, br_ad_res, sizeof(br_ad_res), br_frame, (unsigned long)ctlen, br_frame + ctlen,
                          br_pt) != 0)
            {
                stage = 9;
                failed = 1;
                break;
            }
            rctr++;
            if (ctlen == 0)
                break; /* EOF frame authenticated */
            /* The first payload frame starts the new document. Until then
             * the previous page stays on screen (the caller paints it before
             * the fetch starts). Without this reset a fetch appended its
             * text to the page already there, so a 24 KB results page landed
             * below the start page and the reader never saw it. */
            if (!started)
            {
                br_text_reset(s);
                started = 1;
            }
            if (br_pt[0] == 1u)
            {
                err_page = 1;
                for (i = 1; i < (unsigned long)ctlen; i++) /* bound: BR_CT_MAX */
                {
                    if (br_pt[i] == '\n')
                        br_newline(s);
                    else
                        br_out(s, (char)br_pt[i]);
                }
            }
            else
            {
                for (i = 1; i < (unsigned long)ctlen; i++) /* bound: BR_CT_MAX */
                    br_feed(s, br_pt[i]);
                total += (unsigned long)ctlen - 1u;
            }
        }
        if (s->text_len >= (uint16_t)BR_MAX_TEXT)
        {
            s->truncated = 1;
            break;
        }
    }

close:
    (void)br_net_call(net, BR_S_ABORT, br_sock, 0, 0, &rtag, &w1, NULL);
    if (failed || stage != 0)
        goto fail;
    br_finish(s);
    if (err_page)
    {
        s->status = 3;
        s->status_code = 0;
    }
    else
    {
        s->status = 2;
        s->status_code = (uint16_t)(total > 0xFFFFu ? 0xFFFFu : total);
    }
    return 0;

fail:
    s->status = 3;
    s->status_code = (uint16_t)(err_page ? 0 : stage);
    if (err_page)
        s->err_rc = 0; /* a proxy error page is a good tunnel, not a connect rc */
    else
        br_message(s, "Tunnel error", br_fail_body(stage, s->err_rc));
    s->status = 3;
    s->status_code = (uint16_t)stage;
    return -1;
}

#endif /* GUI_BROWSER_TUNNEL_FETCH_H */
