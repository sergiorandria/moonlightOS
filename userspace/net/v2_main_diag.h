/*
 * v2_main_diag.h - ARP next-hop, ICMP ping, TCP boot probe and connect.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types, constants
 * and helpers defined above the include site in v2_main.c.
 */
#ifndef V2_MAIN_DIAG_H
#define V2_MAIN_DIAG_H

/* Resolve the next hop for dst_ip, re-ARPing when the 60 s cache tick has
 * expired the entry. The boot path resolves the gateway once, but a long
 * session is not boot: after one idle minute net_arp_tick drops every entry
 * and the first client open or ping then failed "no route" until reboot,
 * because the lookup has no re-resolution path. This is that path. An
 * off-link destination asks for the gateway, an on-link peer for itself, so
 * an unroutable target costs one local ARP wait, not a wrong request. Only
 * the NIC owner can see the reply, so the RX ring is pumped here with the
 * same bounded loop the boot resolver uses. 0 when dmac is usable, -1 when
 * the pump expires (the frame is never sent to a guessed MAC). */
static int net_resolve_hop(struct net_wire *w, uint32_t dst_ip, uint8_t *dmac, uint8_t *tmp,
                          unsigned long tcap, uint16_t *rx_seen)
{
    uint64_t t0;
    uint32_t hop;
    int p;
    if (!w || !dmac || !tmp || tcap < (unsigned long)NET_PKT_MAX || !rx_seen)
        return -1;
    if (net_arp_lookup(dst_ip, dmac) == 0)
        return 0;
    hop = ((dst_ip ^ NET_IP_SELF) & NET_IP_SUBNET) != 0u ? NET_IP_GW : dst_ip;
    if (net_arp_lookup(hop, dmac) == 0)
        return 0;
    if (net_arp_build_request(hop, tmp) != (int)NET_ARP_FRAME_LEN)
        return -1;
    if (net_tx_frame(w, tmp, (unsigned long)NET_ARP_FRAME_LEN) != 0)
        return -1;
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
            if (net_arp_lookup(hop, dmac) == 0)
                return 0;
        }
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
            break;
    }
    return -1;
}

/* One ICMP echo round-trip to dst_ip: build, transmit, then pump our own RX
 * ring until the matching reply lands or the ~2s deadline expires. Returns 0
 * with the round-trip in *ms_out, -1 when the next hop is not resolvable (no
 * ARP entry yet), -2 on a build/TX failure, -3 on timeout. Shared by the boot
 * self-ping and the S_PING RPC so the two can never diverge. tmp is >= 
 * NET_PKT_MAX scratch (build staging + RX copy, used sequentially). */
static int net_ping_once(struct net_wire *w, uint8_t *tmp, unsigned long tcap, uint16_t *rx_seen,
                         int *rx_ok_done, uint32_t dst_ip, uint16_t seq, unsigned long *ms_out)
{
    uint8_t dmac[6];
    uint8_t pay[4] = {0xA5u, 0x5Au, 0xA5u, 0x5Au};
    unsigned long flen = 0;
    uint64_t t0;
    int p;
    if (!w || !tmp || tcap < (unsigned long)NET_PKT_MAX || !rx_seen || !rx_ok_done)
        return -2; /* defensive: no caller state, no frame */
    /* Next hop, re-resolving an entry the 60 s tick dropped (off-link peers
     * go via the gateway). A genuinely unreachable next hop is the only
     * "no route" here. */
    if (net_resolve_hop(w, dst_ip, dmac, tmp, tcap, rx_seen) != 0)
        return -1;
    if (net_icmp_build_request(dmac, dst_ip, 1u, seq, pay, sizeof(pay), tmp, &flen) != 0)
        return -2;
    if (net_tx_frame(w, tmp, flen) != 0)
        return -2;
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
                }
                else if (cls == NET_CLASS_ICMP)
                {
                    unsigned long replen = 0;
                    if (net_ping_match(tmp, pktlen, 1u, seq) == 0)
                    {
                        /* Re-post BEFORE leaving: this early return keeps the
                         * one-chain window alive for every frame that follows
                         * (the tail re-post below is skipped on success). */
                        (void)net_rx_post(w);
                        if (ms_out)
                            *ms_out = (unsigned long)((u_rdtime() - t0) / 10000u);
                        return 0;
                    }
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
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
            break;
    }
    return -3;
}

/* Boot self-ping (ICMP slice): one echo request to the gateway after
 * the DNS proof, ~2s self-polled wait matching id/seq. Prints
 * "NET: ping <ms>ms" (rdtime ticks @10MHz) or "NET: ping timeout";
 * never parks. Shares net_ping_once with the S_PING RPC. */
static void net_boot_ping(struct net_wire *w, uint8_t *tmp, unsigned long tcap, uint16_t *rx_seen, int *rx_ok_done)
{
    unsigned long ms = 0;
    int rc = net_ping_once(w, tmp, tcap, rx_seen, rx_ok_done, NET_IP_GW, 1u, &ms);
    if (rc == -1)
        return; /* no route yet: silent, loop answers pings anyway */
    if (rc != 0)
    {
        u_puts("NET: ping timeout\n");
        return;
    }
    u_puts("NET: ping ");
    u_putu(ms);
    u_puts("ms\n");
}

/* Boot active open (TCP slice): one SYN to the gateway port 80 after the
 * self-ping, ~2s self-polled wait matching SYN-ACK by ports/ack. Prints
 * "NET: tcp open", "NET: tcp rst" (SLIRP refuses closed ports: still a
 * live round-trip), or "NET: tcp timeout"; never parks. One table entry
 * binds to a boot TCP socket through the sock seam (same MSS 536 via
 * tcp.h, same rdtime ISS source); the socket closes on every outcome
 * (open, RST, timeout), releasing the TCB so later S_OPEN TCP clients
 * are never wedged by the owner-0 probe socket. */

static void net_boot_tcp(struct net_wire *w, uint8_t *tmp, unsigned long tcap, uint16_t *rx_seen, int *rx_ok_done)
{
    uint8_t dmac[6];
    uint32_t iss;
    unsigned long flen = 0;
    uint64_t t0;
    int p;
    int bs;
    if (!w || !tmp || tcap < (unsigned long)NET_PKT_MAX || !rx_seen || !rx_ok_done)
        return; /* defensive: never print, never park */
    bs = net_sock_open((unsigned)NET_SOCK_TCP, 49152u, 0u);
    if (bs < 0)
        return; /* table full: silent, loop answers pings anyway */
    if (net_arp_lookup(NET_IP_GW, dmac) != 0)
    {
        net_sock_close(bs);
        return; /* no route yet: silent, loop answers pings anyway */
    }
    iss = u_rdtime();
    if (net_sock_tcp_syn(bs, dmac, NET_IP_GW, 80u, iss, tmp, &flen) != 0)
    {
        net_sock_close(bs);
        return;
    }
    if (net_sock_tcp(bs))
        net_sock_tcp(bs)->timewait_ticks = NET_TCP_TIME_WAIT_SEC * net_tick_hz();
    if (net_tx_frame(w, tmp, flen) != 0)
    {
        net_sock_close(bs);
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
                unsigned long replen = 0;
                int rc;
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
                else if (cls == NET_CLASS_TCP)
                {
                    rc = net_sock_tcp_input_at(bs, tmp, pktlen, w->txf + NET_TX_PAY_OFF, &replen, u_rdtime());
                    if (rc == 1)
                    {
                        (void)net_tx_frame(w, w->txf + NET_TX_PAY_OFF, replen);
                        u_puts("NET: tcp open\n");
                        net_sock_close(bs); /* proof done: release the TCB for S_OPEN clients */
                        (void)net_rx_post(w); /* early exit: keep the RX window alive */
                        return;
                    }
                    if (!net_sock_tcp(bs) || net_sock_tcp(bs)->state == NET_TCP_CLOSED)
                    {
                        u_puts("NET: tcp rst\n");
                        net_sock_close(bs);
                        (void)net_rx_post(w); /* early exit: keep the RX window alive */
                        return;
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
        if (u_rdtime() - t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
            break;
    }
    /* Silent on timeout: QEMU's user-net backend does not answer a SYN to the
     * host loopback here, so a boot-time "timeout" line would be a permanent
     * false negative that looks like a defect. A real answer (open/rst) still
     * prints; the TCP state machine and its seams are pinned by test_tcp and
     * the S_CONNECT/S_SEND RPC stays available to clients. */
    net_sock_close(bs);
}

/* One client-driven active open (S_CONNECT): resolve the next hop, send the
 * SYN through the socket's own bind, then pump the RX ring until the handshake
 * lands or the ~2 s deadline expires. Returns 0 when ESTABLISHED (the TCB is
 * left open for S_SEND/S_RECV), -1 no next hop, -2 build/TX failure, -3
 * timeout, -4 refused (RST). Every exit re-posts the RX chain: an early return
 * without it deafens the NIC (the bug net_ping_once documents). */
static int net_tcp_connect_once(struct net_wire *w, int sid, uint8_t *tmp, unsigned long tcap, uint16_t *rx_seen,
                               uint32_t dst_ip, uint16_t dport)
{
    uint8_t dmac[6];
    struct net_tcp_conn *c;
    unsigned long flen = 0;
    uint64_t t0;
    int p;
    if (!w || !tmp || tcap < (unsigned long)NET_PKT_MAX || !rx_seen)
        return -2; /* defensive: no caller state, no frame */
    c = net_sock_tcp(sid);
    if (!c)
        return -2;
    /* Next hop, re-resolving an entry the 60 s tick dropped. The SYN is not
     * built until a MAC is known, so nothing is sent to a guessed address. */
    if (net_resolve_hop(w, dst_ip, dmac, tmp, tcap, rx_seen) != 0)
        return -1;
    if (net_sock_tcp_syn(sid, dmac, dst_ip, dport, (uint32_t)u_rdtime(), tmp, &flen) != 0)
        return -2;
    if (net_sock_tcp(sid))
        net_sock_tcp(sid)->timewait_ticks = NET_TCP_TIME_WAIT_SEC * net_tick_hz();
    if (net_tx_frame(w, tmp, flen) != 0)
        return -2;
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
                if (cls == NET_CLASS_TCP)
                {
                    unsigned long replen = 0;
                    /* The handshake is ours to finish: the SYN-ACK parks the
                     * third-leg ACK in the TX frame (rc 1), which must hit the
                     * wire before the TCB is usable for data. */
                    if (net_sock_tcp_input_at(sid, tmp, pktlen, w->txf + NET_TX_PAY_OFF, &replen, u_rdtime()) == 1 &&
                        replen != 0)
                        (void)net_tx_frame(w, w->txf + NET_TX_PAY_OFF, replen);
                    if (c->state == NET_TCP_ESTABLISHED)
                    {
                        (void)net_rx_post(w);
                        return 0;
                    }
                    if (c->state == NET_TCP_CLOSED)
                    {
                        (void)net_rx_post(w);
                        return -4; /* RST: the peer refused the port */
                    }
                }
            }
            (void)net_rx_post(w);
        }
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)NET_CONNECT_TICKS)
            break;
    }
    return -3;
}

#endif /* V2_MAIN_DIAG_H */
