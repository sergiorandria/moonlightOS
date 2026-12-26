/* userspace/gui/browser_tunnel.h - the Browser's transport to the host proxy.
 *
 * The guest has no TLS stack and no certificate store, so it does not pretend
 * to speak HTTPS. The Browser opens one TCP connection to tools/moon_proxy.py
 * (QEMU slirp: guest 10.0.2.2:8088 -> host 127.0.0.1:8088) and every request
 * and response travels in a ChaCha20-Poly1305 frame. The host does the fetch.
 *
 * This header is the one copy of that transport, used by both the standalone
 * Browser app and the server-hosted fallback panel. What differs between
 * them is only what happens to a message that arrives from someone other
 * than the net service while a fetch waits: the app queues it as input, the
 * server dispatches it as a client RPC. `br_net_t.foreign` is that seam.
 *
 * The state machine is unchanged from the server version that has been
 * boot-tested: open a socket on a port nobody just used, read the proxy's
 * 8-byte salt, seal the URL as nonce=salt||1 with AD "MLOS-REQ1", send it as
 * [u32 len][ct][tag], then read [u32 len][ct][tag] response frames until the
 * authenticated empty terminator (counter high bit set, AD "MLOS-RES1").
 * Each plaintext starts with a status byte (0 payload, 1 error text) and is
 * fed to br_feed() byte by byte, so no response-sized buffer is needed.
 *
 * The abortive close is deliberate: the empty terminator IS the end of the
 * stream at the application layer, so the FIN handshake buys nothing and its
 * 2MSL TIME_WAIT would hold the local port and one of the net service's four
 * TCB slots until the next fetch could no longer open a socket.
 *
 * Freestanding: stdint only, no libc, no malloc. All buffers are static.
 */
#ifndef BROWSER_TUNNEL_H
#define BROWSER_TUNNEL_H

#include <stdint.h>

#include "../../kernel/qube.h"
#include "../crypt/aead.h"
#include "browser.h"
#include "display.h"
#include "services/v2_uabi.h"

#define BR_NET_TID 6
#define BR_PROXY_IP 0x0A000202u /* 10.0.2.2: QEMU slirp's host gateway */
#define BR_PROXY_PORT 8088
#define BR_LOCAL_PORT 49154 /* first ephemeral port; shell wget owns 49153 */
#define BR_PORT_SPAN 32u    /* ports 49154..49185: one per fetch */
#define BR_S_OPEN 8
#define BR_S_SEND 9
#define BR_S_TRYRECV 10
#define BR_S_CLOSE 11
#define BR_S_RECV 16
#define BR_S_TIMEOUT 17
#define BR_S_CONNECT 20
#define BR_S_ABORT 21
#define BR_T_FWD 6
#define BR_S_OK 12
#define BR_S_DATA 13
#define BR_S_EMPTY 14
#define BR_CT_MAX 1200                 /* proxy chunks at 1000 plaintext bytes */
#define BR_RECV_TICKS (4UL * u_tick_hz_cached()) /* ~4s, DTB-scaled: host fetch + delayed ACK */
#define BR_RECV_TRIES 6                /* consecutive 4s waits before giving up */
#define BR_TUNNEL_USER_VA 0x80800000UL /* v2_user.ld BASE */
#define BR_TUNNEL_VPN_SLOTS 64         /* kernel/caps.h V2_VPN_SLOTS */

/* The PSK is compiled into both ends for a loopback demo; it gives
 * confidentiality against a passive guest-side observer of the slirp link,
 * not forward secrecy or host authentication. docs/ARCHITECTURE.md says so. */
static const uint8_t br_psk[32] = {0x4D, 0x6F, 0x6F, 0x6E, 0x6C, 0x69, 0x67, 0x68, 0x74, 0x4F, 0x53,
                                   0x20, 0x74, 0x75, 0x6E, 0x6E, 0x65, 0x6C, 0x20, 0x64, 0x65, 0x6D,
                                   0x6F, 0x20, 0x6B, 0x65, 0x79, 0x20, 0x30, 0x30, 0x30, 0x31};
static const uint8_t br_ad_req[9] = {'M', 'L', 'O', 'S', '-', 'R', 'E', 'Q', '1'};
static const uint8_t br_ad_res[9] = {'M', 'L', 'O', 'S', '-', 'R', 'E', 'S', '1'};

/* One transport instance: whose endpoint replies arrive on, and how to
 * handle an unrelated sender. The tunnel is otherwise a plain function of
 * that pair, so the app and the server share it verbatim. */
typedef struct
{
    uint16_t net_tid;  /* the net service compartment */
    uint16_t self_tid; /* this client's RECV endpoint */
    /* A message from a sender that is not the net service. `n` is the word
     * count u_recv returned. Return 1 when it was consumed (queued as input
     * or dispatched as a client RPC), 0 to drop it. */
    int (*foreign)(void *ctx, const uint64_t *in, long n, unsigned long sender);
    void *ctx;
} br_net_t;

static uint32_t br_sock;
static uint16_t br_port_seq;
static uint8_t br_salt[8];
static uint8_t br_ct[BR_CT_MAX];
static uint8_t br_pt[BR_CT_MAX];
static uint8_t br_frame[BR_CT_MAX + 16];
static uint8_t br_rx[4096];
static uint16_t br_rx_len, br_rx_off;

/* First free VPN above the linked image, and its VA. The masked CRC/frame
 * window is per-thread, so both the app and the server use the same rule. */
static unsigned long br_tunnel_scratch(volatile uint8_t **va)
{
    extern uint8_t _v2_end[];
    unsigned long end = (unsigned long)_v2_end;
    unsigned long vpn = (end - BR_TUNNEL_USER_VA + 4095UL) / 4096UL;
    if (end <= BR_TUNNEL_USER_VA || vpn >= (unsigned long)BR_TUNNEL_VPN_SLOTS)
        return 0;
    *va = (volatile uint8_t *)(BR_TUNNEL_USER_VA + vpn * 4096UL);
    return vpn;
}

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

static void br_nonce(const uint8_t salt[8], uint8_t nonce[12], uint32_t ctr)
{
    uint8_t i;
    for (i = 0; i < 8u; i++) /* bound: 8 */
        nonce[i] = salt[i];
    nonce[8] = (uint8_t)(ctr >> 24);
    nonce[9] = (uint8_t)(ctr >> 16);
    nonce[10] = (uint8_t)(ctr >> 8);
    nonce[11] = (uint8_t)ctr;
}

static uint32_t br_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void br_put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* What the failure page says. One sentence per reason: br_wrap breaks it at
 * spaces, and the status strip carries the short label (br_err_reason). */
static const char *br_fail_body(int stage, uint16_t rc)
{
    if (stage == 2)
    {
        if (rc == 4u)
            return "Connection refused: nothing is listening on the host at "
                   "127.0.0.1:8088. Start the proxy with python3 "
                   "tools/moon_proxy.py, then press Enter to retry.";
        if (rc == 3u)
            return "Connect timeout: 10.0.2.2:8088 did not answer within 6 s. "
                   "Check that the boot log printed NET: dhcp and NET: link up, "
                   "then press Enter to retry.";
        if (rc == 1u)
            return "No route: the guest could not resolve the next hop to "
                   "10.0.2.2. Check the boot log for NET: up and NET: link up, "
                   "then press Enter to retry.";
        if (rc == 2u)
            return "The network device refused the SYN. Check the boot log for "
                   "NET: tx ok, then press Enter to retry.";
    }
    return "The browser could not reach the host proxy. Start "
           "tools/moon_proxy.py on the host, then press Home or "
           "Enter to retry. The guest has no TLS stack: the proxy "
           "fetches the page and encrypts the answer.";
}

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

#endif /* BROWSER_TUNNEL_H */
