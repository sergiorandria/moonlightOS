/*
 * v2_main_bootseq.h - boot-once stack, phase-2, DHCP, DNS, ping and TCP bring-up sequence.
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

    /* Task 4 boot self-query: one example.com A query to the gateway
     * after "NET: tx ok", rdtime TXID, ~2s self-polled wait. Prints
     * "NET: dns <ip>" or "NET: dns err=<code>"; never parks (falls
     * through to the service loop). rxcopy doubles as scratch (query
     * staging, frame copy, reply buffer, all sequential). */
    rx_seen = 0;
    rx_ok_done = 0;
    /* DHCP first: it may re-point NET_IP_SELF/GW/DNS for everything
     * below (DNS server, ping target, echo self-check all read the
     * live globals). Fallback keeps the hardcoded SLIRP values. */
    net_boot_dhcp(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_resolve_gw(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_dns(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_ping(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_tcp(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);

#endif /* NET_V2_MAIN_BOOTSEQ_H */
