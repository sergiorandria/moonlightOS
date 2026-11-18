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
 *             GRANT(frame, 6, GRANT_ANY) and announce
 *             [T_FWD 6, slot, len, fnv1a]               -> [S_OK]
 *   recv      S_TRYRECV [10, id, 0, 0] -> [S_DATA, len, slot, 0] with the
 *             payload granted into the kernel-chosen slot: MAP slot, copy,
 *             UNMAP, PT_FREE
 *   release   S_ABORT [21, id, 0, 0]                    -> [S_OK]
 *
 * The release is abortive, not graceful. This client sends
 * `Connection: close`, so the peer's FIN is the end of the response and the
 * socket is in CLOSE_WAIT when the loop exits: an S_CLOSE there sends a FIN,
 * parks the TCB in LAST_ACK and keeps local port 49153 bound until the
 * peer's ACK retires it. The next `wget` binds the same port and hits the
 * duplicate-port check, so one fetch used to wedge every later one. An
 * abort releases the TCB and the port at once, and the RST costs nothing
 * because no payload follows a `Connection: close` response.
 *
 * Slot discipline is part of the protocol: the kernel picks the destination
 * slot (GRANT_ANY) and reports it, so neither side reserves a slot number its
 * own ELF page caps may already hold. Every grant we receive is released with
 * PT_FREE (owner-local) - never REVOKE, which is system-wide and would drop
 * the server's cap to the reply frame it keeps re-granting. The scratch vpn is
 * derived from the link-time image end (_v2_end) instead of a constant, so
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
#define SH_HTTP_S_SEND 9
#define SH_HTTP_S_TRYRECV 10
#define SH_HTTP_S_OK 12
#define SH_HTTP_S_DATA 13
#define SH_HTTP_S_EMPTY 14
#define SH_HTTP_S_ERR 15
#define SH_HTTP_S_CONNECT 20
#define SH_HTTP_S_ABORT 21

/* Payload transfer slots/tags (mirrors v2_main.c's T_FWD + slot protocol). */
#define SH_HTTP_T_FWD 6
#define SH_HTTP_KIND_TCP 2

#define SH_HTTP_USER_VA 0x80800000UL /* v2_user.ld BASE: vpn = (va-BASE)>>12 */
/* The per-thread user-VM window (kernel/caps.h V2_VPN_SLOTS). This used to be
 * 32 while the shell image was smaller; `wget` then failed with rc=-103 once
 * _v2_end crossed page 32, because the scratch page had no vpn left. Keep it
 * equal to the kernel's window, like the browser's BR_TUNNEL_VPN_SLOTS. */
#define SH_HTTP_VPN_SLOTS 64
#define SH_HTTP_MAX_REQ 256   /* a GET request is ~80B; the wire MSS is 536 */
#define SH_HTTP_MAX_BODY 4096 /* printed response budget (streamed, not buffered) */
/* A real site adds slirp's host-side connect and fetch to the round trip, so
 * the first DATA can land well after 400 quick polls even though 10.0.2.2
 * answers at once (that used to print "no response"). The loop still exits
 * on the first FIN/EMPTY or at SH_HTTP_MAX_BODY, so a bigger bound only
 * changes how long a silent peer takes to give up. */
#define SH_HTTP_POLLS 4000
#define SH_HTTP_EP 1 /* the shell's own endpoint (its tid) */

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
/* `wget -o <file>` skips the HTTP header block before storing body bytes. The
 * rolling window matches either terminator ("\r\n\r\n" or a bare "\n\n"), and
 * it carries across segments: a terminator may straddle two S_DATA replies. */
static int sh_http_skip_hdr;
static unsigned long sh_http_hdr_win;
/* Word 2 of the last reply. S_DATA carries the grant slot there (the kernel
 * picks it with GRANT_ANY), so the drain needs it; every other tag leaves 0.
 * The shell is single-threaded, so one cell is race-free. */
static uint64_t sh_http_reply2;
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

/* `wget [-o <file>] <a.b.c.d> [port] [path]`: one HTTP/1.0 GET. Without -o the
 * response is printed as it arrives; with -o the BODY (headers stripped) is
 * appended into the VFS file, which `sync` seals to the disk and boot restores.
 * The port defaults to 80 and the path to "/". */
static SH_NOINLINE int cmd_wget(int argc, char **argv)
{
    uint32_t ip = 0;
    unsigned long port = 80;
    const char *path = "/";
    const char *out_path = 0;
    char out_res[VFS_PATH_MAX];
    int out_idx = -1;
    int argi = 1;
    uint64_t rtag = 0, w1 = 0, sid = 0;
    unsigned long reqlen = 0;
    unsigned long total = 0;
    int polls;

    if (argc > 1 && argv[1][0] == '-' && argv[1][1] != '\0')
    {
        if (vfs_strcmp(argv[1], "-o") == 0 && argc > 2)
        {
            out_path = argv[2];
            argi = 3;
        }
        else
        {
            sh_puts("wget: usage: wget [-o <file>] <a.b.c.d> [port] [path]\n");
            return 2;
        }
    }
    if (argc <= argi)
    {
        sh_puts("wget: usage: wget [-o <file>] <a.b.c.d> [port] [path]\n");
        return 2;
    }
    if (sh_net_parse_ip(argv[argi], &ip) != 0)
    {
        sh_puts("wget: bad address: ");
        sh_puts(argv[argi]);
        sh_putc('\n');
        return 2;
    }
    if (argc > argi + 1)
    {
        unsigned long p = 0;
        int digits = 0;
        const char *s = argv[argi + 1];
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
    if (argc > argi + 2)
        path = argv[argi + 2];

    /* 0. `-o <file>`: create/truncate the destination before any bytes move,
     * so an unwritable path fails before the connection is opened. */
    if (out_path)
    {
        vfs_resolve_path(sh_cwd, out_path, out_res, sizeof(out_res));
        out_idx = vfs_find(out_res);
        if (out_idx < 0)
            out_idx = vfs_create_node(out_res, 0);
        if (out_idx < 0 || vfs_nodes[out_idx].is_dir)
        {
            sh_file_error("wget", out_path, "Cannot create file");
            return 1;
        }
        (void)vfs_write_file(out_idx, "", 0, 0); /* truncate an existing file */
        sh_http_skip_hdr = 1;
        sh_http_hdr_win = 0;
    }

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
        (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
        return 1;
    }

    /* 3. Build the request in the static buffer (no stack pressure). */
    {
        const char *pre = "GET ";
        const char *mid = " HTTP/1.0\r\nHost: ";
        const char *host = argv[argi];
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
    /* The payload announcement is only honored from the sender that just did
     * the routing phase (single-flight pend_* in the server), so S_SEND must
     * come first: [S_SEND, sock, ip, port] -> [S_OK]. */
    rtag = 0;
    w1 = 0;
    if (sh_http_call(SH_HTTP_S_SEND, sid, (uint64_t)ip, (uint64_t)port, &rtag, &w1) != 0 ||
        rtag != (uint64_t)SH_HTTP_S_OK)
    {
        sh_puts("wget: send phase refused (rc=");
        sh_print_ulong((unsigned long)(unsigned int)(rtag == (uint64_t)SH_HTTP_S_ERR ? w1 : sh_http_rc));
        sh_puts(")\n");
        (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
        return 1;
    }
    if (sh_http_put(sh_http_req, reqlen, &rtag, &w1) != 0)
    {
        sh_puts("wget: send failed (rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_http_rc);
        sh_puts(")\n");
        (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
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
        got = sh_http_drain((unsigned long)w1, (unsigned long)sh_http_reply2, out_idx);
        if (got <= 0)
            break;
        total += (unsigned long)got;
        if (total >= (unsigned long)SH_HTTP_MAX_BODY)
            break;
    }
    (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
    if (total == 0)
    {
        sh_puts("wget: no response\n");
        return 1;
    }
    if (out_idx >= 0)
    {
        /* vfs_write_file caps a node at VFS_FILE_MAX-1 bytes; say so instead
         * of pretending a long download was stored whole. */
        unsigned long stored = (unsigned long)vfs_nodes[out_idx].size;
        sh_puts("wget: saved ");
        sh_print_ulong(stored);
        sh_puts(" bytes to ");
        sh_puts(out_path);
        if (stored >= (unsigned long)VFS_FILE_MAX - 1UL)
            sh_puts(" (truncated: VFS file limit)");
        sh_putc('\n');
        return 0;
    }
    sh_putc('\n');
    return 0;
}

#endif /* SHELL_HTTP_H */
