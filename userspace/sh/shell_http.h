/*
 * shell_http.h - `wget`: an HTTP/1.0 GET over the net service's TCP sockets
 *
 * This is the first *user* of the socket RPC (shell_net.h only borrows
 * S_STATUS/S_PING). A client compartment has no NIC and no frame window shared
 * with the driver, so a request/response runs over two grants:
 *
 *   open      S_OPEN [8, NET_SOCK_TCP, local_port, 0]  -> [S_OK, id]
 *   connect   S_CONNECT [20, id, ip, port]             -> [S_OK] (ESTABLISHED)
 *   send      PT_ALLOC a frame, MAP it, write the request, UNMAP, then
 *             GRANT(frame, 6, NET_IN_SLOT) and announce
 *             [T_FWD 6, slot, len, fnv1a]               -> [S_OK]
 *   recv      S_TRYRECV [10, id, 0, 0] -> [S_DATA, len] with the payload
 *             granted into slot NET_SDATA_SLOT: MAP slot, copy, UNMAP, REVOKE
 *   close     S_CLOSE [11, id, 0, 0]                    -> [S_OK]
 *
 * Slot discipline is part of the protocol: the server's GRANT fails when our
 * receive slot is still occupied, so every S_DATA is followed by a REVOKE, and
 * the request frame is revoked after its payload is accepted. The scratch vpn
 * is derived from the link-time image end (_v2_end) instead of a constant, so
 * image growth can never map a frame over live code (fail closed instead).
 *
 * Host builds (unit tests include shell_core.h without a kernel) take the
 * moonlight_invoke stub, which fails closed: `wget` reports the service as
 * unavailable rather than hanging.
 */

#ifndef SHELL_HTTP_H
#define SHELL_HTTP_H

#include "../../kernel/qube.h" /* qube_fnv1a: the payload hash net verifies */
#include "../lib/moonlight.h"
#include "shell_net.h" /* SH_NET_TID, SH_NET_EP, reply matching */

/* Net RPC tags used here (mirrors userspace/net/v2_main.c). */
#define SH_HTTP_S_OPEN 8
#define SH_HTTP_S_TRYRECV 10
#define SH_HTTP_S_CLOSE 11
#define SH_HTTP_S_OK 12
#define SH_HTTP_S_DATA 13
#define SH_HTTP_S_EMPTY 14
#define SH_HTTP_S_ERR 15
#define SH_HTTP_S_CONNECT 20

/* Payload transfer slots/tags (mirrors v2_main.c's T_FWD + slot protocol). */
#define SH_HTTP_T_FWD 6
#define SH_HTTP_KIND_TCP 2
#define SH_HTTP_IN_SLOT 8  /* where net MAPs a client's outgoing payload */
#define SH_HTTP_DATA_SLOT 10 /* where net GRANTs a received payload */

#define SH_HTTP_USER_VA 0x80800000UL /* v2_user.ld BASE: vpn = (va-BASE)>>12 */
#define SH_HTTP_VPN_SLOTS 32
#define SH_HTTP_MAX_REQ 256   /* a GET request is ~80B; the wire MSS is 536 */
#define SH_HTTP_MAX_BODY 4096 /* printed response budget (streamed, not buffered) */
#define SH_HTTP_POLLS 400     /* bound: receive attempts before giving up */
#define SH_HTTP_EP 1          /* the shell's own endpoint (its tid) */

#if defined(__riscv)
static inline int sh_http_send(uint32_t ep, void *m) { return moonlight_send(ep, m); }
static inline int sh_http_recv(uint32_t ep, void *m) { return moonlight_recv(ep, m); }
static inline long sh_http_invoke(uint32_t op, long a1, long a2, long a3) { return moonlight_invoke(op, a1, a2, a3); }
#else
static inline int sh_http_send(uint32_t ep, void *m)
{
    (void)ep;
    (void)m;
    return -1;
}
static inline int sh_http_recv(uint32_t ep, void *m)
{
    (void)ep;
    (void)m;
    return -1;
}
static inline long sh_http_invoke(uint32_t op, long a1, long a2, long a3)
{
    (void)op;
    (void)a1;
    (void)a2;
    (void)a3;
    return -1;
}
#endif

/* Last transport/service failure (0 when the last call succeeded). */
static int sh_http_rc;
/* The request is small and built once per run, so it gets a static buffer (the
 * shell's stack frame is tiny). The RESPONSE is never buffered: it is streamed
 * straight out of the granted frame, because the whole ELF must fit the
 * kernel's 32-page user window - a 4 KiB response buffer pushed the .bss
 * segment past it and the image stopped loading (V2_ERR_OVERFLOW at spawn). */
static uint8_t sh_http_req[SH_HTTP_MAX_REQ];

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

/* Stage a payload into a fresh frame and hand it to the net service at
 * SH_HTTP_IN_SLOT, then announce it as T_FWD with the FNV-1a of the bytes.
 * The frame slot is revoked on every path: a leaked slot would starve the
 * next transfer. Returns 0 when net answered S_OK. */
static SH_NOINLINE int sh_http_put(const uint8_t *pay, unsigned long len, uint64_t *rtag, uint64_t *w1)
{
    volatile uint8_t *va = 0;
    unsigned long vpn;
    long slot;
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
            sh_puts("DBG map slot=");
            sh_print_ulong((unsigned long)slot);
            sh_puts(" vpn=");
            sh_print_ulong(vpn);
            sh_puts(" rc=");
            sh_print_ulong((unsigned long)(unsigned int)mrc);
            sh_putc('\n');
            sh_http_rc = (int)mrc;
            (void)sh_http_invoke(MOONLIGHT_INV_REVOKE, slot, 0, 0);
            return -1;
        }
    }
    for (i = 0; i < len; i++) /* bound: SH_HTTP_MAX_REQ */
        va[i] = pay[i];
    (void)sh_http_invoke(MOONLIGHT_INV_UNMAP, (long)vpn, 0, 0);
    {
        long grc = sh_http_invoke(MOONLIGHT_INV_GRANT, slot, (long)SH_NET_TID, (long)SH_HTTP_IN_SLOT);
        if (grc != 0)
        {
            sh_puts("DBG grant slot=");
            sh_print_ulong((unsigned long)slot);
            sh_puts(" rc=");
            sh_print_ulong((unsigned long)(unsigned int)grc);
            sh_putc('\n');
            sh_http_rc = (int)grc;
            (void)sh_http_invoke(MOONLIGHT_INV_REVOKE, slot, 0, 0);
            return -1;
        }
    }
    *rtag = 0;
    /* Announcement shape: [T_FWD, slot, len, fnv1a] - the hash is word 3, which
     * the server recomputes over the mapped payload before accepting it. */
    rc = sh_http_call(SH_HTTP_T_FWD, (uint64_t)SH_HTTP_IN_SLOT, (uint64_t)len,
                      qube_fnv1a(pay, len), rtag, w1);
    (void)sh_http_invoke(MOONLIGHT_INV_REVOKE, SH_HTTP_IN_SLOT, 0, 0);
    if (rc != 0 || *rtag != (uint64_t)SH_HTTP_S_OK)
    {
        sh_puts("DBG fwd rc=");
        sh_print_ulong((unsigned long)(unsigned int)rc);
        sh_puts(" tag=");
        sh_print_ulong((unsigned long)*rtag);
        sh_puts(" w1=");
        sh_print_ulong((unsigned long)*w1);
        sh_putc('\n');
        if (*rtag == (uint64_t)SH_HTTP_S_ERR)
            sh_http_rc = (int)*w1;
        return -1;
    }
    return 0;
}

/* Drain one S_DATA reply: MAP the granted frame, print exactly the announced
 * length, UNMAP, REVOKE (the server's next GRANT needs the slot free). Returns
 * bytes printed, or -1. The frame behind the grant is a whole page, so the
 * announced length is the only safe bound - an unbounded read would print
 * stale bytes from the previous segment. */
static SH_NOINLINE long sh_http_drain(unsigned long want)
{
    volatile uint8_t *va = 0;
    unsigned long vpn;
    unsigned long i;

    vpn = sh_http_scratch(&va);
    if (vpn == 0 || !va || want == 0)
        return -1;
    if (want > (unsigned long)SH_HTTP_MAX_BODY)
        want = (unsigned long)SH_HTTP_MAX_BODY;
    if (sh_http_invoke(MOONLIGHT_INV_MAP, (long)SH_HTTP_DATA_SLOT, (long)vpn, 0) != 0)
        return -1;
    for (i = 0; i < want; i++) /* bound: SH_HTTP_MAX_BODY */
        sh_putc((char)va[i]);
    (void)sh_http_invoke(MOONLIGHT_INV_UNMAP, (long)vpn, 0, 0);
    (void)sh_http_invoke(MOONLIGHT_INV_REVOKE, (long)SH_HTTP_DATA_SLOT, 0, 0);
    return (long)want;
}

/* `wget <a.b.c.d> [port] [path]`: one HTTP/1.0 GET, response printed as it
 * arrives. The port defaults to 80 and the path to "/". */
static SH_NOINLINE int cmd_wget(int argc, char **argv)
{
    uint32_t ip = 0;
    unsigned long port = 80;
    const char *path = "/";
    uint64_t rtag = 0, w1 = 0, sid = 0;
    unsigned long reqlen = 0;
    unsigned long total = 0;
    int polls;

    if (argc < 2)
    {
        sh_puts("wget: usage: wget <a.b.c.d> [port] [path]\n");
        return 2;
    }
    if (sh_net_parse_ip(argv[1], &ip) != 0)
    {
        sh_puts("wget: bad address: ");
        sh_puts(argv[1]);
        sh_putc('\n');
        return 2;
    }
    if (argc >= 3)
    {
        unsigned long p = 0;
        int digits = 0;
        const char *s = argv[2];
        while (*s >= '0' && *s <= '9') /* bound: short arg string */
        {
            p = p * 10UL + (unsigned long)(*s - '0');
            if (p > 65535UL)
            {
                sh_puts("wget: bad port\n");
                return 2;
            }
            s++;
            digits++;
        }
        if (!digits || *s != '\0' || p == 0)
        {
            sh_puts("wget: bad port\n");
            return 2;
        }
        port = p;
    }
    if (argc >= 4)
        path = argv[3];

    /* 1. Bind a local TCP socket (the bound port is the demux key). */
    rtag = 0;
    if (sh_http_call(SH_HTTP_S_OPEN, (uint64_t)SH_HTTP_KIND_TCP, 49153, 0, &rtag, &sid) != 0 ||
        rtag != (uint64_t)SH_HTTP_S_OK)
    {
        sh_puts("wget: net service unavailable (rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_http_rc);
        sh_puts(")\n");
        return 1;
    }

    /* 2. Active open: S_OK means the handshake completed in the server
     * ([S_CONNECT, sock, ip, port]). */
    rtag = 0;
    w1 = 0;
    if (sh_http_call(SH_HTTP_S_CONNECT, sid, (uint64_t)ip, (uint64_t)port, &rtag, &w1) != 0 ||
        rtag != (uint64_t)SH_HTTP_S_OK)
    {
        unsigned long code = (unsigned long)w1;
        sh_puts("wget: ");
        sh_net_put_ip(ip);
        sh_putc(':');
        sh_print_ulong(port);
        sh_puts(": connect failed (");
        if (code == 1)
            sh_puts("no route");
        else if (code == 2)
            sh_puts("send failed");
        else if (code == 3)
            sh_puts("timeout");
        else if (code == 4)
            sh_puts("connection refused");
        else
        {
            sh_puts("rc=");
            sh_print_ulong(code);
        }
        sh_puts(")\n");
        (void)sh_http_call(SH_HTTP_S_CLOSE, sid, 0, 0, &rtag, &w1);
        return 1;
    }

    /* 3. Build the request in the static buffer (no stack pressure). */
    {
        const char *pre = "GET ";
        const char *mid = " HTTP/1.0\r\nHost: ";
        const char *host = argv[1];
        const char *end = "\r\nUser-Agent: moonsh/0.3\r\nConnection: close\r\n\r\n";
        unsigned long k;
        for (k = 0; pre[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)pre[k];
        for (k = 0; path[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)path[k];
        for (k = 0; mid[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)mid[k];
        for (k = 0; host[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)host[k];
        for (k = 0; end[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)end[k];
    }
    if (sh_http_put(sh_http_req, reqlen, &rtag, &w1) != 0)
    {
        sh_puts("wget: send failed (rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_http_rc);
        sh_puts(")\n");
        (void)sh_http_call(SH_HTTP_S_CLOSE, sid, 0, 0, &rtag, &w1);
        return 1;
    }

    /* 4. Receive until the peer closes (S_EMPTY twice in a row) or we hit the
     * print budget. Each S_DATA is one segment; the body is echoed verbatim so
     * a terminal can show the real response. */
    for (polls = 0; polls < SH_HTTP_POLLS; polls++) /* bound: SH_HTTP_POLLS */
    {
        long got;
        rtag = 0;
        if (sh_http_call(SH_HTTP_S_TRYRECV, sid, 0, 0, &rtag, &w1) != 0)
            break;
        if (rtag == (uint64_t)SH_HTTP_S_EMPTY)
        {
            /* A FIN may arrive after the last data segment; give the stack a
             * few yields to retire the connection, then stop. */
            if (total > 0)
                break;
            (void)moonlight_yield();
            continue;
        }
        if (rtag != (uint64_t)SH_HTTP_S_DATA)
            break;
        got = sh_http_drain((unsigned long)w1);
        if (got <= 0)
            break;
        total += (unsigned long)got;
        if (total >= (unsigned long)SH_HTTP_MAX_BODY)
            break;
    }
    (void)sh_http_call(SH_HTTP_S_CLOSE, sid, 0, 0, &rtag, &w1);
    if (total == 0)
    {
        sh_puts("wget: no response\n");
        return 1;
    }
    sh_putc('\n');
    return 0;
}

#endif /* SHELL_HTTP_H */
