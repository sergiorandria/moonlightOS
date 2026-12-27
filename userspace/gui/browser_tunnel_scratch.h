/*
 * browser_tunnel_scratch.h - per-thread scratch VPN selection.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_SCRATCH_H
#define GUI_BROWSER_TUNNEL_SCRATCH_H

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

#endif /* GUI_BROWSER_TUNNEL_SCRATCH_H */
