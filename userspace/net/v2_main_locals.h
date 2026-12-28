/*
 * v2_main_locals.h - service-loop locals and image-overflow guard.
 *
 * Verbatim split from net/v2_main.c; included only inside net_main in v2_main.c. Not standalone: uses net_main locals.
 */
#ifndef NET_V2_MAIN_LOCALS_H
#define NET_V2_MAIN_LOCALS_H

    struct net_wire wire;
    uint8_t rxcopy[NET_PKT_MAX];        /* RX frame copy (max 1514B wire frame) */
    uint8_t park_pay[NET_UDP_PARK_PAY]; /* parked payload: persists across iterations */
    uint32_t park_ip;
    uint16_t park_dport;
    uint16_t park_sport;
    unsigned long park_len;
    uint64_t park_t0;
    int park_valid;
    uint16_t rx_seen;
    int rx_ok_done;
    int pend_valid;         /* S_SEND routing phase outstanding */
    unsigned long pend_snd; /* ... from this kernel-stamped sender */
    int pend_sock;          /* ... for this socket */
    uint32_t pend_ip;       /* ... to this destination */
    uint16_t pend_port;
    uint64_t pend_t0; /* ... armed at S_SEND accept; ~2s expiry, same timebase */
    long reply_slot;  /* PT_ALLOC'd S_DATA reply frame (-1 when none) */

    /* The scratch vpn must sit above the linked image: MAPping a granted frame
     * over .text would replace live code with attacker-supplied bytes. The
     * linker provides _v2_end, so a grown image fails closed here instead of
     * silently corrupting the mapping. */
    /* Scale the model's 10 MHz-domain ages to this timebase (60 s). */
    net_arp_set_timeout_ticks(NET_ARP_TIMEOUT_SEC * net_tick_hz());
    if ((unsigned long)_v2_end > NET_TX_VA)
    {
        u_puts("NET: image overflow\n");
        u_park();
    }

#endif /* NET_V2_MAIN_LOCALS_H */
