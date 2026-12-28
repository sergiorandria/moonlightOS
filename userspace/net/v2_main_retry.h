/*
 * v2_main_retry.h - TCP retransmit and abort wake pass.
 *
 * Verbatim split from net/v2_main.c; included only inside the net_main service loop. Not standalone: uses loop locals.
 */
#ifndef NET_V2_MAIN_RETRY_H
#define NET_V2_MAIN_RETRY_H

        /* TCP retransmit (slice Sec 2, RFC 793 section 3.7): per-entry due
         * check over all 4 table entries (Task 2 multi-TCB: 4 x the old
         * bounded cost, so a second entry's expiry never strands while
         * the first holds), on the same pass that pumps RX below. A
         * resend transmits that entry's parked bytes verbatim; exhaustion
         * parks an RST|ACK, aborts that entry's TCB to CLOSED, and wakes
         * that entry's armed waiter once with S_ERR via ASEND (the poll
         * already cleared it, so this fires exactly once; the socket stays
         * open for an explicit close). The wake gates on the aborting
         * entry's own socket (a first-entry check would drop a later
         * entry's wake). A TIME_WAIT linger expires silently here (no
         * frame, no wake: the port frees for rebind). Arming happens on the TX passes
         * above, never here, so resends never reset the retry budget. */
        {
            int rs;
            for (rs = 0; rs < NET_TCP_MAX; rs++) /* bound: 4 */
            {
                int rsid = net_sock_tcp_slot_sid(rs);
                unsigned r_owner = 0;
                int r_wait = 0;
                int trc;
                unsigned long rlen = 0;
                const uint8_t *rtx;
                if (rsid < 0)
                    continue;
                trc = net_sock_tcp_retry_poll_one(rsid, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS, &r_owner, &r_wait);
                if (trc != 1 && trc != 2)
                    continue;
                rtx = net_sock_tcp_tx_for(rsid, &rlen);
                if (rtx && rlen >= 14u && rlen <= (unsigned long)NET_PKT_MAX)
                    (void)net_tx_frame(&wire, rtx, rlen);
                if (trc == 2 && r_wait)
                {
                    if (net_owner_live((long)rsid, r_owner))
                        net_wake_reply((unsigned long)r_owner, (uint64_t)S_ERR, 0);
                }
            }
        }

#endif /* NET_V2_MAIN_RETRY_H */
