/*
 * v2_main_rewrap.h - approved rewrap handler.
 *
 * Verbatim split from vault v2_main.c; included only by v2_main.c
 * in the vault single-TU build. Not standalone: shares KEK table,
 * VMK state and RNG hooks defined in this TU.
 */
#ifndef V2_MAIN_REWRAP_H
#define V2_MAIN_REWRAP_H

        if ((unsigned long)buf[1] == (unsigned long)VAULT_REWRAP)
        {
            /* Approved rewrap: broker row pins src == 3 (AdminVM), so
             * this deliver rotates only an admin-approved slot. arg0 =
             * KEK table slot, arg1 = our cap-table slot holding the
             * granted frame with the new 32B KEK (4 words, never SEND
             * words). Header writeback is Task 4 (cryptblk owns the
             * disk); the in-memory table rotates immediately. */
            unsigned long slot = (unsigned long)buf[2];
            unsigned long kekslot = (unsigned long)buf[3];
            uint8_t newkek[32];
            uint8_t salt[8];
            layout_slot_t newrec;
            unsigned long got = 0;
            int done = 0;
            for (i = 0; i < sizeof(newkek); i++) /* bound: 32 */
                newkek[i] = 0;
            for (i = 0; i < sizeof(salt); i++) /* bound: 8 */
                salt[i] = 0;
            if (slot < 8UL && keks[slot].valid && vmk_valid &&
                u_invoke(V2_INV_MAP, (long)kekslot, (long)VAULT_SCRATCH_VPN, 0) == 0)
            {
                for (i = 0; i < 4UL; i++)
                { /* bound: 4 (KEK words) */
                    if (u_invoke(V2_INV_READ, (long)VAULT_SCRATCH_VPN, (long)(newkek + i * 8UL), 0) != 0)
                        break;
                    got++;
                }
            }
            u_invoke(V2_INV_UNMAP, (long)VAULT_SCRATCH_VPN, 0, 0);
            if (got == 4UL && drbg_generate_production(salt, sizeof(salt)) == 0)
            {
                /* Fresh production-DRBG salt per wrap (fail-closed above:
                 * a catastrophic gate trip denies instead of wrapping
                 * with the zeroed salt). */
                if (slot_wrap(newkek, vmk, salt, keks[slot].label, (uint32_t)KDF_ITERS_DEFAULT, &newrec) == 0)
                {
                    /* Rotation: the slot's KEK becomes the new KEK. The
                     * fresh record stages on-stack and is wiped; its
                     * header writeback rides Task 4's cryptblk path. */
                    for (i = 0; i < 32UL; i++) /* bound: 32 (KEK bytes) */
                        keks[slot].key[i] = newkek[i];
                    done = 1;
                    slot_wipe(&newrec);
                }
            }
            crypt_wipe(newkek, sizeof(newkek));
            crypt_wipe(salt, sizeof(salt));
            if (done)
            {
                u_puts("VAULT: rewrap ok\n");
            }
            else
            {
                u_puts("VAULT: deny\n");
            }
            continue;
        }

#endif /* V2_MAIN_REWRAP_H */
