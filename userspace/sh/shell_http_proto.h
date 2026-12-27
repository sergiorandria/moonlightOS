/*
 * shell_http_proto.h - RPC tag constants and syscall wrappers.
 *
 * Verbatim split from shell_http.h; included only by shell_http.h in
 * the shell single-TU build. Not standalone: shares client state and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_HTTP_PROTO_H
#define SHELL_HTTP_PROTO_H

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

#endif /* SHELL_HTTP_PROTO_H */
