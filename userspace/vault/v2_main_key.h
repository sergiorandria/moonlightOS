/*
 * v2_main_key.h - T_KEY grant handoff to cryptblk.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * vault single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_KEY_H
#define V2_MAIN_KEY_H

/* T_KEY handoff: move the 32-byte VMK to cryptblk by GRANT, never by SEND.
 *
 * GREP-GATE BOUNDARY (Task 6): this function contains no u_puts/u_putc
 * calls. No key bytes reach any log: the notice carries (tag, slot) only,
 * the ack carries (tag, slot) only, and every failure path wipes.
 *
 * Sequence: PT_ALLOC frame -> MAP at scratch -> 4x WRITE words -> MINT
 * R-only copy -> GRANT to CRYPT_TID/CRYPT_KEY_SLOT -> SEND [T_KEY, slot]
 * (blocks until cryptblk RECVs: rendezvous backpressure, firewall
 * precedent) -> RECV [T_KEY_ACK, slot] from CRYPT_QUBE (T_CALLs seen here
 * get INVALID so direct waiters never wedge; strays drop silently),
 * tick-bounded: each wakeup re-checks an rdtime deadline (V2_YIELD between
 * passes so the acking peer is scheduled promptly); on expiry the frame
 * is zero-wiped, UNMAPped and REVOKEed, then this thread parks (never
 * wedges holding frame+grant; expiry prints NO marker — the missing
 * release audit fails the gate instead) -> zero-wipe frame -> UNMAP ->
 * REVOKE. Returns 0 ok, -1 fail-closed.
 */
static long key_release(unsigned long slot, const uint8_t *vmk32)
{
    long c0 = -1;
    long c1 = -1;
    unsigned long i;
    uint64_t zero = 0;
    uint64_t note[4];
    if (!vmk32 || slot >= 8UL)
        return -1;
    c0 = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    if (c0 < 0 || c0 >= 32L)
        return -1;
    if (u_invoke(V2_INV_MAP, c0, (long)VAULT_SCRATCH_VPN, 0) != 0)
        return -1;
    for (i = 0; i < 4UL; i++)
    { /* bound: 4 (VMK words) */
        if (u_invoke(V2_INV_WRITE, (long)VAULT_SCRATCH_VPN, (long)(vmk32 + i * 8UL), 0) != 0)
        {
            u_invoke(V2_INV_UNMAP, (long)VAULT_SCRATCH_VPN, 0, 0);
            (void)u_invoke(V2_INV_REVOKE, c0, 0, 0);
            return -1;
        }
    }
    /* Attenuate RW -> R-only: first free ladder slot wins (MINT fails
     * INVALID on occupied dst, fail-closed per try). */
    for (i = VAULT_MINT_LO; i < VAULT_MINT_HI; i++)
    { /* bound: 8 */
        if (u_invoke(V2_INV_MINT, c0, (long)V2_RIGHT_R, (long)i) == 0)
        {
            c1 = (long)i;
            break;
        }
    }
    if (c1 < 0 || u_invoke(V2_INV_GRANT, c1, (long)CRYPT_TID, (long)CRYPT_KEY_SLOT) != 0)
    {
        u_invoke(V2_INV_UNMAP, (long)VAULT_SCRATCH_VPN, 0, 0);
        (void)u_invoke(V2_INV_REVOKE, c0, 0, 0);
        return -1;
    }
    note[0] = (uint64_t)T_KEY;
    note[1] = (uint64_t)slot;
    note[2] = 0;
    note[3] = 0;
    if (u_send(9, note, 4) != 0)
    {
        u_invoke(V2_INV_UNMAP, (long)VAULT_SCRATCH_VPN, 0, 0);
        (void)u_invoke(V2_INV_REVOKE, c0, 0, 0);
        return -1;
    }
    /* Tick-bounded ack wait (Task 4 ratification): each pass blocks in
     * RECV until some message arrives, then re-checks the deadline, so
     * the wait ends on any wakeup after expiry. V2_YIELD between passes
     * schedules the acking peer promptly (never a spin). */
    {
        uint64_t t0 = u_rdtime();
        int acked = 0;
        long p;
        for (p = 0; p < 2000000L; p++)
        { /* bound: VAULT_ACK_POLL_BOUND */
            uint64_t ack[4];
            unsigned long snd = 0;
            unsigned long sqb = 0;
            unsigned long ovf = 0;
            long n = u_recv(8, ack, 4, &snd, &sqb, &ovf);
            if (n >= 1 && ack[0] == (uint64_t)T_CALL)
            {
                u_reply(snd, R_INVALID);
            }
            else if (n >= 2 && ack[0] == (uint64_t)T_KEY_ACK && (unsigned long)ack[1] == slot &&
                     sqb == (unsigned long)CRYPT_QUBE)
            {
                acked = 1;
                break;
            }
            /* stray: silent drop, no reply (no waiter on ack/deliver paths) */
            u_yield();
            if (u_rdtime() - t0 > (uint64_t)VAULT_ACK_TIMEOUT_TICKS)
                break;
        }
        /* Cryptblk READ the words (ack is the proof): wipe the frame
         * before dropping the caps so no VMK bytes linger in a freed
         * frame. The wipe runs on the expiry path too: never wedge
         * holding frame+grant. Wipe/revoke failures are NOT swallowed:
         * they take the same park path as ack expiry below (no marker;
         * this function stays u_puts-free per the Task-6 boundary). */
        {
            int hygiene_failed = 0;
            for (i = 0; i < 4UL; i++) /* bound: 4 (VMK words) */
            {
                if (u_invoke(V2_INV_WRITE, (long)VAULT_SCRATCH_VPN, (long)&zero, 0) != 0)
                    hygiene_failed = 1;
            }
            u_invoke(V2_INV_UNMAP, (long)VAULT_SCRATCH_VPN, 0, 0);
            if (u_invoke(V2_INV_REVOKE, c0, 0, 0) != 0)
                hygiene_failed = 1;
            if (!acked || hygiene_failed)
                u_park(); /* expiry or hygiene failure: NO marker; the missing audit fails the gate */
        }
        return 0;
    }
}

#endif /* V2_MAIN_KEY_H */
