/*
 * v2_main_bootseq.h - boot-once stack, phase-2 and DHCP bring-up sequence.
 *
 * Verbatim split from net/v2_main.c; included only inside net_main in v2_main.c. Not standalone: uses net_main locals.
 */
#ifndef NET_V2_MAIN_BOOTSEQ_H
#define NET_V2_MAIN_BOOTSEQ_H

    u_puts("NET: up\n");
    /* Boot-once stack init: reseeds the ARP table (gateway) and flushes
     * the datagram queue. Called exactly once, never per-frame. */
    net_stack_init();
    net_phase2(&wire);

    /* DHCP lease at boot: it may re-point NET_IP_SELF/GW/DNS for the
     * service loop (every later send reads the live globals). Fallback
     * keeps the hardcoded SLIRP values. No DNS/ping/TCP self-probes run
     * at boot; resolution and connects happen on demand via socket RPC.
     * rxcopy doubles as scratch (query staging, frame copy, reply
     * buffer, all sequential). */
    rx_seen = 0;
    rx_ok_done = 0;
    net_boot_dhcp(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);

#endif /* NET_V2_MAIN_BOOTSEQ_H */
