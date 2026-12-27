/*
 * v2_main_boot_dhcp.h - boot DHCP client.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types, constants
 * and helpers defined above the include site in v2_main.c.
 */
#ifndef V2_MAIN_BOOT_DHCP_H
#define V2_MAIN_BOOT_DHCP_H

/* Boot DHCP client (DISCOVER/OFFER/REQUEST/ACK, RFC 2131): runs after
 * "NET: tx ok", before DNS (DNS may need the leased server). Each leg
 * has a ~2s rdtime deadline with RX pumps shared with the DNS idiom;
 * any failure prints "NET: dhcp err=<code>" and keeps the hardcoded
 * SLIRP values (never parks). On ACK the lease applies to the live
 * address state and a gratuitous ARP re-announces when the IP changed.
 * tmp must be >= NET_PKT_MAX; only scalars live in this frame. */
static void net_boot_dhcp(struct net_wire *w, uint8_t *tmp, unsigned long tcap, uint16_t *rx_seen, int *rx_ok_done)
{
    uint32_t xid;
    unsigned long flen = 0;
    struct net_dhcp_lease ls;
    uint32_t old_ip;
    uint64_t t0;
    int p;
    int got_offer = 0;
    int got_ack = 0;
    if (!w || !tmp || tcap < (unsigned long)NET_PKT_MAX || !rx_seen || !rx_ok_done)
        return; /* defensive: never print, never park */
    xid = u_rdtime() & 0xFFFFFFFFu;
    if (xid == 0u)
        xid = 1u;
    if (net_dhcp_build_discover(xid, tmp, &flen) != 0)
    {
        u_puts("NET: dhcp err=-2\n");
        return;
    }
    if (net_tx_frame(w, tmp, flen) != 0)
    {
        u_puts("NET: dhcp err=-2\n");
        return;
    }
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
                    if (!got_offer && net_dhcp_parse_offer(tmp, pktlen, xid, &ls) == 0)
                    {
                        got_offer = 1;
                        /* The break below leaves the pump before its tail, so
                         * re-post here: the window keeps one RX chain in
                         * flight, and a missing re-post wedges RX for the
                         * whole rest of the boot (this was latent while the
                         * DISCOVER checksum was broken and no reply came). */
                        (void)net_rx_post(w);
                        break;
                    }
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
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)NET_BOOT_PROBE_TICKS)
            break;
    }
    if (!got_offer)
    {
        net_queue_drain(tmp, tcap); /* drop DHCP chatter queued by net_stack_rx */
        u_puts("NET: dhcp err=-3\n");
        return;
    }
    if (net_dhcp_build_request(xid, &ls, tmp, &flen) != 0)
    {
        u_puts("NET: dhcp err=-2\n");
        return;
    }
    if (net_tx_frame(w, tmp, flen) != 0)
    {
        u_puts("NET: dhcp err=-2\n");
        return;
    }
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
                    if (net_dhcp_parse_ack(tmp, pktlen, xid, &ls) == 0)
                    {
                        got_ack = 1;
                        (void)net_rx_post(w); /* same reason as the OFFER leg */
                        break;
                    }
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
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)NET_BOOT_PROBE_TICKS)
            break;
    }
    if (!got_ack)
    {
        net_queue_drain(tmp, tcap);
        u_puts("NET: dhcp err=-3\n");
        return;
    }
    old_ip = NET_IP_SELF;
    net_dhcp_apply(&ls);
    net_queue_drain(tmp, tcap);
    u_puts("NET: dhcp ");
    net_put_ip(NET_IP_SELF);
    u_putc('\n');
    if (NET_IP_SELF != old_ip)
    {
        /* Re-announce under the leased address (gratuitous ARP:
         * request with spa == tpa == new IP). */
        if (net_arp_build_request(NET_IP_SELF, w->txf + NET_TX_PAY_OFF) == (int)NET_ARP_FRAME_LEN)
            (void)net_tx_frame(w, w->txf + NET_TX_PAY_OFF, (unsigned long)NET_ARP_FRAME_LEN);
    }
}

#endif /* V2_MAIN_BOOT_DHCP_H */
