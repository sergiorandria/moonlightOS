/*
 * v2_main_loop.h - WAIT loop, ask display and operator-verdict decision.
 *
 * Verbatim split from adminvm/v2_main.c; included only inside adminvm_main in v2_main.c. Not standalone: uses adminvm_main locals.
 */
#ifndef ADMINVM_LOOP_H
#define ADMINVM_LOOP_H

    uint64_t stash[4];
    long stash_n = 0;
    int have_stash = 0;

    for (;;) { /* bound: inf - WAIT loop */
        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        long n;

        if (have_stash)
        {
            /* An ask that arrived during the previous verdict wait. */
            buf[0] = stash[0];
            buf[1] = stash[1];
            buf[2] = stash[2];
            buf[3] = stash[3];
            n = stash_n;
            have_stash = 0;
        }
        else
        {
            (void)u_wait(); /* wake on broker NOTIFY (bits carry no hash) */
            n = u_recv(4, buf, 4, &snd, &sqb, &ovf);
        }
        (void)snd;
        (void)sqb;
        (void)ovf;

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
            int approved = 0;
            int decided = 0;
            unsigned ticks = 0;

            u_puts("ADMIN: ask idx=");
            u_putdec((long)idx);
            u_puts(" rpc=");
            u_putdec((long)rpc);
            u_puts(" hash=");
            u_puthex64(h);
            u_putc('\n');
            /* Operator verdict arrives from the shell (approve/deny
             * applets, EP4 tag T_VERDICT, hash-pinned). No verdict
             * within ~30 ticks auto-denies: approval is never the
             * default, and a walked-away operator cannot wedge the
             * asking client forever. */
            u_puts("ADMIN: approve? shell: approve <idx> <hash> | deny <idx> <hash> (auto-deny on timeout)\n");

            while (!decided)
            {
                long bits = u_wait();
                if (bits & 0x10)
                {
                    uint64_t vb[4];
                    unsigned long vs = 0, vq = 0, vo = 0;
                    long vn = u_recv(4, vb, 4, &vs, &vq, &vo);
                    (void)vs;
                    (void)vq;
                    (void)vo;
                    if (vn >= 4 && vb[0] == (uint64_t)T_VERDICT &&
                        vb[1] == (uint64_t)idx && vb[3] == h)
                    {
                        approved = vb[2] != 0;
                        decided = 1;
                    }
                    else if (vn >= 4 && vb[0] == (uint64_t)T_ASK && !have_stash)
                    {
                        /* Next ask queued behind this one: stash it for
                         * the next outer iteration (1-deep). */
                        stash[0] = vb[0];
                        stash[1] = vb[1];
                        stash[2] = vb[2];
                        stash[3] = vb[3];
                        stash_n = vn;
                        have_stash = 1;
                    }
                    else if (vn >= 1)
                    {
                        /* Unrelated/stale verdict: put it back for its
                         * owner (cooperative addressed EPs). */
                        u_send(3, vb, (unsigned long)vn);
                    }
                }
                if (!decided && (bits & 0x20))
                {
                    if (++ticks >= 30u)
                        decided = 1; /* timeout: deny (approved stays 0) */
                }
            }

            dec[0] = T_DECIDE;
            dec[1] = idx;
            dec[2] = approved ? 1u : 0u;
            dec[3] = h; /* pinned hash: broker re-checks */
            u_send(3, dec, 4);

            u_puts("ADMIN: decided idx=");
            u_putdec((long)idx);
            u_puts(approved ? " approve\n" : " deny\n");
        }
    }

#endif /* ADMINVM_LOOP_H */
