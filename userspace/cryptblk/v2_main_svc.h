/*
 * v2_main_svc.h - cryptblk service loop and direct FS/deliver/key handlers.
 *
 * Verbatim body fragment from v2_main.c; included inside cryptblk_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef V2_MAIN_SVC_H
#define V2_MAIN_SVC_H

    /* Service loop (production path: direct FS ops, approved format
     * delivers, vault T_KEY notices). At boot no live traffic exists on
     * the single rendezvous, so this blocks until the clean park. */
    for (;;) { /* bound: inf - service loop */
        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        unsigned long tag;
        long n = u_recv(9, buf, 4, &snd, &sqb, &ovf);

        if (n < 1) {
            u_reply(snd, R_INVALID);
            continue;
        }
        tag = (unsigned long)buf[0];

        /* The disk cache owns st->io while it holds a sector. Ops that
         * reuse st->io (FS, BLK0, format, key consume, liveness) run with
         * the cache flushed and dropped; the D* ops keep it so a run of
         * writes pays one decrypt/seal per sector instead of per word. */
        if (!(tag == (unsigned long)T_CALL && n >= 2 &&
              ((unsigned long)buf[1] == (unsigned long)CR_FS_DGET ||
               (unsigned long)buf[1] == (unsigned long)CR_FS_DPUT ||
               (unsigned long)buf[1] == (unsigned long)CR_FS_DSYNC))) {
            if (disk_flush(&st) != 0)
                disk_drop(&st);
            disk_drop(&st);
        }

        if (tag == (unsigned long)MSG_PING) {
            /* Liveness responder: the shell's boot prober pings tid 9 and
             * requires the pong before it prints its prompt, so this proves
             * the service runs and serves IPC even when the boot demo failed
             * (cr_demo_fail falls through to this loop in deny-only mode).
             * No crypt state is touched. */
            u_reply(snd, (long)MSG_PONG);
            continue;
        }

        if (tag == (unsigned long)T_CALL && n >= 4) {
            unsigned long op = (unsigned long)buf[1];
            unsigned long a = (unsigned long)buf[2];
            unsigned long b = (unsigned long)buf[3];
            if (op == (unsigned long)CR_FS_OPEN && b == 0) {
                long nfd = fs_open(&st, a, sqb, snd);
                if (nfd < 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                {
                    uint64_t rp[2];
                    rp[0] = 0;
                    rp[1] = (uint64_t)nfd;
                    u_send(snd, rp, 2);
                }
                continue;
            }
            if (op == (unsigned long)CR_FS_READ) {
                /* a = fd (probe file), b = 8-byte word offset (< 512). */
                int idx = fd_lookup(&st, a, snd);
                uint64_t w;
                unsigned long k;
                if (idx != 0 || b >= 512UL || !st.vmk_valid) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                if (sec_read(&st, (unsigned long)st.files[0].start,
                             st.io) != 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                w = 0;
                for (k = 0; k < 8UL; k++) /* bound: 8 */
                    w |= (uint64_t)st.io[b * 8UL + k] << (8u * k);
                crypt_wipe(st.io, CR_IO_SZ);
                {
                    uint64_t rp[2];
                    rp[0] = 0;
                    rp[1] = w;
                    u_send(snd, rp, 2);
                }
                continue;
            }
            if (op == (unsigned long)CR_FS_WRITE) {
                /* a = fd (probe file), b = data word; appends at the
                 * fd offset (auto-advance 8B; single-sector file). */
                int idx = fd_lookup(&st, a, snd);
                unsigned long off;
                if (idx != 0 || !st.vmk_valid) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                off = st.fds[a].off;
                if (off + 8UL > 4096UL) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                if (sec_read(&st, (unsigned long)st.files[0].start,
                             st.io) != 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                {
                    unsigned long k;
                    uint64_t wv = b;
                    for (k = 0; k < 8UL; k++) /* bound: 8 */
                        st.io[off + k] = (uint8_t)(wv >> (8u * k));
                }
                if (sec_write(&st, (unsigned long)st.files[0].start,
                              st.io) != 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                crypt_wipe(st.io, CR_IO_SZ);
                st.fds[a].off = off + 8UL;
                u_reply(snd, 0);
                continue;
            }
            if (op == (unsigned long)CR_FS_CLOSE && b == 0) {
                if (fs_close(&st, a, snd) != 0)
                    u_reply(snd, R_INVALID);
                else
                    u_reply(snd, 0);
                continue;
            }
            if (op == (unsigned long)CR_FS_STAT && b == 0) {
                int idx = fd_lookup(&st, a, snd);
                if (idx < 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                {
                    uint64_t rp[4];
                    rp[0] = 0;
                    rp[1] = (uint64_t)st.files[idx].owner;
                    rp[2] = st.files[idx].start;
                    rp[3] = st.files[idx].len;
                    u_send(snd, rp, 4);
                }
                continue;
            }
            if (op == (unsigned long)CR_FS_DGET) {
                /* a = 8-byte word offset in the persistent region (<
                 * CR_DISK_LEN*512): reply is the word. Label-independent
                 * like the FS ops (the region holds no secrets of ours). */
                uint64_t w = 0;
                if (disk_get(&st, a, &w) != 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                {
                    uint64_t rp[2];
                    rp[0] = 0;
                    rp[1] = w;
                    u_send(snd, rp, 2);
                }
                continue;
            }
            if (op == (unsigned long)CR_FS_DPUT) {
                /* a = word offset, b = data word. Buffered: the sector
                 * reaches the volume on sector change or CR_FS_DSYNC. */
                if (disk_put(&st, a, (uint64_t)b) != 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                u_reply(snd, 0);
                continue;
            }
            if (op == (unsigned long)CR_FS_DSYNC) {
                if (disk_flush(&st) != 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                u_reply(snd, 0);
                continue;
            }
            if (op == (unsigned long)CR_FS_BLK0) {
                /* a = 4K sector, b = 8-byte word offset (< 512): raw
                 * ciphertext word, any label, no VMK (the
                 * label-independence pin). Bounds via blk4k_read. */
                uint64_t w;
                unsigned long k;
                if (b >= 512UL) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                if (blk4k_read(&st, a, st.io) != 0) {
                    u_reply(snd, R_INVALID);
                    continue;
                }
                w = 0;
                for (k = 0; k < 8UL; k++) /* bound: 8 */
                    w |= (uint64_t)st.io[b * 8UL + k] << (8u * k);
                crypt_wipe(st.io, CR_IO_SZ);
                {
                    uint64_t rp[2];
                    rp[0] = 0;
                    rp[1] = w;
                    u_send(snd, rp, 2);
                }
                continue;
            }
            u_reply(snd, R_INVALID);
            continue;
        }

        if (tag == (unsigned long)T_DELIVER && n >= 4 &&
            (unsigned long)buf[1] == (unsigned long)VOL_FORMAT &&
            sqb == (unsigned long)QREXEC_QUBE) {
            /* Approved format: format-if-absent. Silent when the volume
             * exists (no waiter on deliver paths); the marker only on
             * an actual fresh format. Vault-seeded format (see file
             * header); the AdminVM-attended fresh-KEK format is
             * future work. The seed is fetched handler-local and wiped
             * on every path; a vault DENY skips the format fail-closed
             * with no state change. */
            if (blk4k_read(&st, 0, st.io) == 0 &&
                layout_parse(st.io, (unsigned long)LAYOUT_HEADER_USED,
                             &st.hdr) == 0) {
                st.hdr_valid = 1;
                crypt_wipe(st.io, CR_IO_SZ);
                continue;
            }
            {
                uint8_t dseed[32];
                unsigned long k;
                int fok;
                for (k = 0; k < 32UL; k++) /* bound: 32 (seed bytes) */
                    dseed[k] = 0;
                fok = crypt_get_seed(dseed);
                if (fok)
                    fok = (crypt_format(&st, dseed) == 0) ? 1 : 0;
                crypt_wipe(dseed, sizeof(dseed));
                if (fok)
                    u_puts("CRYPT: formatted\n");
            }
            continue;
        }

        if (tag == (unsigned long)T_KEY && n >= 2 &&
            sqb == (unsigned long)VAULT_QUBE) {
            /* Vault release notice: consume silently (zero prints on
             * the ack path, Step-0 ratification). A completed handoff
             * mounts the volume when not yet mounted. */
            if (key_consume(&st, (unsigned long)buf[1]) != 0)
                continue;
            if (st.nfiles != 3 && super_load(&st) != 0) {
                crypt_wipe(st.vmk, sizeof(st.vmk));
                st.vmk_valid = 0;
            }
            continue;
        }

        /* Not ours: silent drop, no reply (no waiter on these paths). */
    }

#endif /* V2_MAIN_SVC_H */
