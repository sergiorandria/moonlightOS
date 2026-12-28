/*
 * v2_main_unwrap.h - deliver gate and approved unwrap handler.
 *
 * Verbatim split from vault v2_main.c; included only by v2_main.c
 * in the vault single-TU build. Not standalone: shares KEK table,
 * VMK state and RNG hooks defined in this TU.
 */
#ifndef V2_MAIN_UNWRAP_H
#define V2_MAIN_UNWRAP_H

        if (tag != (unsigned long)T_DELIVER || n < 4 || sqb != (unsigned long)QREXEC_QUBE)
            continue; /* not ours: silent drop, no reply (no waiter) */

        if ((unsigned long)buf[1] == (unsigned long)VAULT_UNWRAP)
        {
            /* Approved unwrap: broker row pins src == 0, so this deliver
             * releases only the slot naming that qube's KEK. arg0 = KEK
             * table slot, arg1 = our cap-table slot holding the
             * cryptblk-granted record frame (64B image: wrapped[48] |
             * salt[8] | iters LE32 | label LE32). Single exit: every
             * path below lands on the one audit print + one wipe set. */
            unsigned long slot = (unsigned long)buf[2];
            unsigned long recslot = (unsigned long)buf[3];
            uint8_t img[64];
            layout_slot_t rec;
            uint8_t oneshot[32];
            unsigned long got = 0;
            int done = 0;
            int iters0 = 0;
            for (i = 0; i < sizeof(img); i++) /* bound: 64 */
                img[i] = 0;
            for (i = 0; i < sizeof(oneshot); i++) /* bound: 32 */
                oneshot[i] = 0;
            if (slot < 8UL && keks[slot].valid && u_invoke(V2_INV_MAP, (long)recslot, (long)VAULT_SCRATCH_VPN, 0) == 0)
            {
                for (i = 0; i < 8UL; i++)
                { /* bound: 8 (record words) */
                    if (u_invoke(V2_INV_READ, (long)VAULT_SCRATCH_VPN, (long)(img + i * 8UL), 0) != 0)
                        break;
                    got++;
                }
            }
            /* UNMAP is a no-op unless the MAP above succeeded (fail-closed
             * model op); the scratch vpn never holds a live mapping here. */
            u_invoke(V2_INV_UNMAP, (long)VAULT_SCRATCH_VPN, 0, 0);
            if (got == 8UL)
            {
                for (i = 0; i < 48UL; i++) /* bound: 48 (wrapped bytes) */
                    rec.wrapped[i] = img[i];
                for (i = 0; i < 8UL; i++) /* bound: 8 (slot salt) */
                    rec.salt[i] = img[48UL + i];
                rec.iters = layout_ld32le(img + 56);
                rec.label = layout_ld32le(img + 60);
                /* Policy check, explicit (parse-ok is not policy-ok: the
                 * layout codec accepts any u32 here; the vault refuses
                 * the zero work factor before any crypto runs). */
                if (rec.iters == 0)
                {
                    iters0 = 1;
                }
                else if (slot_unwrap(keks[slot].key, &rec, oneshot) == 0 && key_release(slot, oneshot) == 0)
                {
                    done = 1;
                }
                slot_wipe(&rec);
            }
            crypt_wipe(img, sizeof(img));
            crypt_wipe(oneshot, sizeof(oneshot));
            if (done)
            {
                /* Release audit: the event only, never key bytes. */
                u_puts("AUD: release slot=");
                u_putdigit(slot);
                u_putc('\n');
            }
            else if (iters0)
            {
                u_puts("VAULT: deny iters0\n");
            }
            else
            {
                u_puts("VAULT: deny\n");
            }
            continue;
        }

#endif /* V2_MAIN_UNWRAP_H */
