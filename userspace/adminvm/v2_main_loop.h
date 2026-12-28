/*
 * v2_main_loop.h - WAIT loop, ask display and fail-closed deny decision.
 *
 * Verbatim split from adminvm/v2_main.c; included only inside adminvm_main in v2_main.c. Not standalone: uses adminvm_main locals.
 */
#ifndef ADMINVM_LOOP_H
#define ADMINVM_LOOP_H

    for (;;) { /* bound: inf - WAIT loop */
        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        long n;

        (void)u_wait(); /* wake on broker NOTIFY (bits carry no hash) */
        (void)snd;
        (void)sqb;
        (void)ovf;

        n = u_recv(4, buf, 4, &snd, &sqb, &ovf);
        if (n < 4 || buf[0] != (uint64_t)T_ASK) {
            /* Not ours: put it back for the broker (cooperative addressed EPs).
             * Short/empty takes have nothing to return. */
            if (n >= 1)
                u_send(3, buf, (unsigned long)n);
            continue;
        }

        {
            unsigned long idx = (unsigned long)buf[1];
            unsigned long rpc = (unsigned long)buf[2];
            uint64_t h = buf[3];
            uint64_t dec[4];

            u_puts("ADMIN: ask idx=");
            u_putdec((long)idx);
            u_puts(" rpc=");
            u_putdec((long)rpc);
            u_puts(" hash=");
            u_puthex64(h);
            u_putc('\n');
            /* Console y/n prompt via PUTC; no GETC in the V2 UABI, so this
             * staged service denies. Never auto-approve (STAGING.md). */
            u_puts("ADMIN: approve? [y/n] n (no input path: deny)\n");

            dec[0] = T_DECIDE;
            dec[1] = idx;
            dec[2] = 0; /* deny: fail closed without a real decision */
            dec[3] = h; /* pinned hash: broker re-checks */
            u_send(3, dec, 4);

            u_puts("ADMIN: decided idx=");
            u_putdec((long)idx);
            u_putc('\n');
        }
    }

#endif /* ADMINVM_LOOP_H */
