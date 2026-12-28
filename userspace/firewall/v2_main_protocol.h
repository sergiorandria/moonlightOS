/*
 * v2_main_protocol.h - endpoint tags, replies, wiring, scratch and reload bounds.
 *
 * Verbatim split from firewall/v2_main.c; included only by v2_main.c in the firewall single-TU build.
 */
#ifndef FIREWALL_PROTOCOL_H
#define FIREWALL_PROTOCOL_H

#define T_CALL 1
#define T_DELIVER 5
#define T_FWD 6
#define T_DONE 7

#define R_OK 0L
#define R_INVALID (-1L)

/* Boot wiring (kernel/services.h): this compartment is T_FIREWALL, the net
 * stub is T_NET, and the recompute-grant names the net thread id because cap
 * ops address tids. */

#define FW_SCRATCH_MAP_VPN 8
/* Cap-table capacity, mirrored from kernel/caps.h: the payload announcement
 * names the slot its grant landed in (the kernel picks it), bounded by this.
 * A pinned slot number is never safe here - the compartment's own ELF page
 * caps occupy the low slots, so slot 8 became a code page as the image grew. */
#define FW_CAP_SLOTS 64

/* Scratch vpn 8 -> 0x80808000 (the ELF image occupies only the low vpns;
 * verified < 8 pages at build). One frame-window formula: ML_U_FRAME_VA. */
#define FW_SCRATCH_VA ML_U_FRAME_VA(FW_SCRATCH_MAP_VPN)

/* Reload blob bound: 1 count byte + FW_MAX_RULES * 8B entries = 129 max;
 * 256 is a generous page-local bound for the pre-validate length check. */
#define FW_RELOAD_MAXLEN 256UL

#endif /* FIREWALL_PROTOCOL_H */
