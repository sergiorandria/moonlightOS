/*
 * v2_main_tick.h - wait wake, ARP expiry and parked-send timeouts.
 *
 * Verbatim split from net/v2_main.c; included only inside the net_main service loop. Not standalone: uses loop locals.
 */
#ifndef NET_V2_MAIN_TICK_H
#define NET_V2_MAIN_TICK_H

        long bits = u_wait(); /* wakes on NIC IRQ (0x1), queued message (0x10),
                                 or the 1 Hz tick (0x20: timers/sweep only) */
        uint64_t now = u_rdtime();

        /* ARP-table expiry runs on the same timebase as the IRQ timeout. */
        net_arp_tick(now);

        /* Parked-send timeout: drop exactly once. (The ARP-learn path
         * below sends exactly once; park_valid clears in exactly one of
         * the two places per parked datagram.) */
        if (park_valid && now - park_t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
            park_valid = 0;

        /* S_SEND routing-phase timeout: a payload announcement that never
         * arrives must not wedge later senders (single-flight pending).
         * Same ~2s timebase as the parked datagram above. The routing
         * phase already answered S_OK, so the sender is (or is about to
         * be) RECV-waiting for the payload-phase reply: expiry must
         * deliver that reply (S_ERR via ASEND, never blocks) instead of
         * clearing silently, or a late payload would fall through to the
         * silent drop and the sender would wait forever. A payload that
         * lands after the wake finds pend_valid clear and drops without
         * a second reply, preserving exactly-one-reply. */
        if (pend_valid && now - pend_t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
        {
            pend_valid = 0;
            net_wake_reply(pend_snd, (uint64_t)S_ERR, 0);
        }

#endif /* NET_V2_MAIN_TICK_H */
