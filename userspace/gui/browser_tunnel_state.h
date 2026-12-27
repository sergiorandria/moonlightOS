/*
 * browser_tunnel_state.h - static transport buffers and counters.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_STATE_H
#define GUI_BROWSER_TUNNEL_STATE_H

static uint32_t br_sock;
static uint16_t br_port_seq;
static uint8_t br_salt[8];
static uint8_t br_ct[BR_CT_MAX];
static uint8_t br_pt[BR_CT_MAX];
static uint8_t br_frame[BR_CT_MAX + 16];
static uint8_t br_rx[4096];
static uint16_t br_rx_len, br_rx_off;

#endif /* GUI_BROWSER_TUNNEL_STATE_H */
