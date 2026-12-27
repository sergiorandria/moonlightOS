/*
 * browser_tunnel_defs.h - transport constants, PSK, AD labels and client instance.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_DEFS_H
#define GUI_BROWSER_TUNNEL_DEFS_H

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

#endif /* GUI_BROWSER_TUNNEL_DEFS_H */
