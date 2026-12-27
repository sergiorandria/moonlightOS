/*
 * v2_main_boot_dns.h - boot DNS self-query.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types, constants
 * and helpers defined above the include site in v2_main.c.
 */
#ifndef V2_MAIN_BOOT_DNS_H
#define V2_MAIN_BOOT_DNS_H

/* Task 4 boot DNS self-query (net-sockets Task 4, spec Sec 4). Fires once
 * after "NET: tx ok": opens an ephemeral UDP socket, builds one
 * "example.com" A query (rdtime TXID), sends it to the gateway
 * (10.0.2.2:53, ARP-seeded by net_arp_init), then polls the datagram
 * queue with an rdtime ~2s deadline + V2_YIELD between polls (self-call
 * net_udp_recv, no IPC round-trip). Each poll pumps the RX used ring
 * (level check, same discipline as the service loop) so the response is
 * observed without blocking the server. The codec does not check TXIDs
 * (Task 3 review advisory): resp bytes [0..1] are compared to the query
 * TXID here before parsing; mismatches are dropped and polling
 * continues. One retry with a fresh TXID on timeout (UDP loss to
 * the user-net backend was observed dropping a boot resolve).
 * Prints "NET: dns <ip>" or "NET: dns err=<code>" (-1 EMPTY:
 * matched but no usable A; -2 TRUNC: malformed/TC or local build/send
 * failure; -3 TIMEOUT: nothing usable within the deadline, a Task-4
 * log-layer code). Any failure falls through to the service loop: this
 * never parks. tmp must be >= NET_PKT_MAX (the caller's rxcopy); only
 * scalars live in this frame. */
/* After a DHCP lease the ARP table no longer holds a usable next hop:
 * net_dhcp_apply drops the boot-seeded gateway artifact because it carried our
 * own MAC. Every off-link probe below (DNS, ICMP, TCP) routes through the
 * gateway MAC, so resolve it once here: one ARP request plus the shared ~2s RX
 * pump (net_stack_rx learns the reply). Silent on failure - each probe reports
 * its own error. tmp is request-build scratch first, then the RX copy, used
 * sequentially. */
static void net_boot_resolve_gw(struct net_wire *w, uint8_t *tmp, unsigned long tcap, uint16_t *rx_seen,
                                int *rx_ok_done)
{
    uint8_t dmac[6];
    uint64_t t0;
    int p;
    if (!w || !tmp || tcap < (unsigned long)NET_PKT_MAX || !rx_seen || !rx_ok_done)
        return;
    if (net_arp_lookup(NET_IP_GW, dmac) == 0)
        return; /* still seeded/live */
    if (net_arp_build_request(NET_IP_GW, tmp) != (int)NET_ARP_FRAME_LEN)
        return;
    if (net_tx_frame(w, tmp, (unsigned long)NET_ARP_FRAME_LEN) != 0)
        return;
    t0 = u_rdtime();
    for (p = 0; p < NET_POLL_BOUND; p++)
    { /* bound: NET_POLL_BOUND */
        if (w->rxu->idx != *rx_seen)
        {
            unsigned long wlen = (unsigned long)w->rxu->ring[*rx_seen % w->rx_qnum].len;
            uint32_t isr;
            net_fence();
            (*rx_seen)++;
            isr = net_r(w->regs, NET_R_ISTATUS);
            if (isr)
                net_w(w->regs, NET_R_IACK, isr);
            net_fence();
            if (wlen >= (unsigned long)NET_VIRTIO_HDR + 14u &&
                wlen <= (unsigned long)NET_VIRTIO_HDR + (unsigned long)NET_PKT_MAX)
            {
                unsigned long pktlen = wlen - (unsigned long)NET_VIRTIO_HDR;
                unsigned long i;
                for (i = 0; i < pktlen; i++) /* bound: 1514 */
                    tmp[i] = w->rxf[NET_RX_PAY_OFF + i];
                (void)net_stack_rx(tmp, pktlen); /* ARP branch learns the MAC */
            }
            (void)net_rx_post(w);
            if (net_arp_lookup(NET_IP_GW, dmac) == 0)
                return;
        }
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
            break;
    }
}

#define NET_DNS_PORT 53u
static void net_boot_dns(struct net_wire *w, uint8_t *tmp, unsigned long tcap, uint16_t *rx_seen, int *rx_ok_done)
{
    uint16_t txid;
    uint16_t sport;
    unsigned long qlen = 0;
    unsigned long flen = 0;
    int sid = -1;
    int rc;
    uint64_t t0;
    int p;
    if (!w || !tmp || tcap < (unsigned long)NET_PKT_MAX || !rx_seen || !rx_ok_done)
        return; /* defensive: never print, never park */
    sport = (uint16_t)(0xC000u | (u_rdtime() & 0x3FFFu)); /* nonzero ephemeral */
    sid = net_sock_open((unsigned)NET_SOCK_UDP, sport, 0u);
    if (sid < 0)
    {
        u_puts("NET: dns err=-2\n");
        return;
    }
    /* Two attempts: UDP to the user-net backend can lose a packet, and
     * a boot resolve that dies on first loss flakes the smoke gate.
     * A late reply to attempt 1 is ignored during attempt 2 (TXID). */
    for (int attempt = 0; attempt < 2; attempt++)
    {
    txid = (uint16_t)((u_rdtime() & 0xFFFFu) ^ (unsigned)attempt * 0x9E37u);
    if (net_dns_build_query("example.com", txid, tmp, &qlen) != 0)
    {
        u_puts("NET: dns err=-2\n");
        net_sock_close(sid);
        return;
    }
    rc = net_stack_udp_send(NET_IP_DNS, (uint16_t)NET_DNS_PORT, sport, tmp, qlen, w->txf + NET_TX_PAY_OFF, &flen);
    if (rc != 0 || net_tx_frame(w, w->txf + NET_TX_PAY_OFF, flen) != 0)
    {
        u_puts("NET: dns err=-2\n");
        net_sock_close(sid);
        return;
    }
    t0 = u_rdtime();
    for (p = 0; p < NET_POLL_BOUND; p++)
    { /* bound: NET_POLL_BOUND */
        int k;
        net_arp_tick(u_rdtime());
        /* Wire RX pump: level-check the used ring every iteration (same
         * discipline as the service loop below). */
        if (w->rxu->idx != *rx_seen)
        {
            unsigned long wlen = (unsigned long)w->rxu->ring[*rx_seen % w->rx_qnum].len;
            uint32_t isr;
            net_fence();
            (*rx_seen)++;
            isr = net_r(w->regs, NET_R_ISTATUS);
            if (isr)
                net_w(w->regs, NET_R_IACK, isr);
            net_fence();
            if (wlen >= (unsigned long)NET_VIRTIO_HDR + 14u &&
                wlen <= (unsigned long)NET_VIRTIO_HDR + (unsigned long)NET_PKT_MAX)
            {
                unsigned long pktlen = wlen - (unsigned long)NET_VIRTIO_HDR;
                unsigned long i;
                int cls;
                for (i = 0; i < pktlen; i++) /* bound: 1514 */
                    tmp[i] = w->rxf[NET_RX_PAY_OFF + i];
                cls = net_stack_rx(tmp, pktlen);
                if (cls == NET_CLASS_UDP)
                {
                    if (!*rx_ok_done)
                    {
                        u_puts("NET: rx ok\n");
                        *rx_ok_done = 1;
                    }
                }
                else if (cls == NET_CLASS_ICMP)
                {
                    unsigned long replen = 0;
                    if (net_stack_icmp_reply(tmp, pktlen, w->txf + NET_TX_PAY_OFF, &replen) == 0)
                        (void)net_tx_frame(w, w->txf + NET_TX_PAY_OFF, replen);
                }
                else if (cls == NET_CLASS_ARP)
                {
                    uint32_t rip = 0;
                    uint8_t rmac[6];
                    if (net_arp_need_reply(&rip, rmac) &&
                        net_arp_build_reply(tmp, pktlen, w->txf + NET_TX_PAY_OFF) == (int)NET_ARP_FRAME_LEN)
                        (void)net_tx_frame(w, w->txf + NET_TX_PAY_OFF, (unsigned long)NET_ARP_FRAME_LEN);
                }
            }
            /* Re-post the RX chain for the next frame: the window keeps one
             * chain in flight, so the just-consumed one is replaced here. */
            (void)net_rx_post(w);
        }
        /* Drain this poll's arrivals; exactly one reply expected. */
        for (k = 0; k <= (int)NET_UDP_QDEPTH; k++) /* bound: 4+1 */
        {
            int trunc = 0;
            int ngot = net_udp_recv(tmp, tcap, 0, 0, &trunc);
            uint32_t ip = 0;
            if (ngot == -(NET_ERR_EMPTY))
                break;
            if (ngot < 2 || trunc)
                continue; /* short/truncated: not ours, keep waiting */
            if (tmp[0] != (uint8_t)(txid >> 8) || tmp[1] != (uint8_t)(txid & 0xFFu))
                continue; /* TXID mismatch (Task 3 advisory): not ours */
            rc = net_dns_parse_a(tmp, (unsigned long)ngot, &ip);
            if (rc == 0)
            {
                u_puts("NET: dns ");
                net_put_ip(ip);
                u_putc('\n');
            }
            else if (rc == -(NET_ERR_EMPTY))
            {
                u_puts("NET: dns err=-1\n");
            }
            else
            {
                u_puts("NET: dns err=-2\n");
            }
            net_queue_drain(tmp, tcap);
            net_sock_close(sid);
            return;
        }
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)NET_BOOT_PROBE_TICKS)
            break;
    }
    } /* attempt loop: deadline expiry resends once, then reports */
    /* Deadline with nothing usable: report, clean up, fall through to
     * the service loop (never park). */
    net_queue_drain(tmp, tcap);
    net_sock_close(sid);
    u_puts("NET: dns err=-3\n");
}

#endif /* V2_MAIN_BOOT_DNS_H */
