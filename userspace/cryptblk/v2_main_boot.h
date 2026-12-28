/*
 * v2_main_boot.h - boot demo seed fetch, volume provisioning, unlock and mount.
 *
 * Verbatim body fragment from v2_main.c; included inside cryptblk_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef V2_MAIN_BOOT_H
#define V2_MAIN_BOOT_H

    /* Single vault seed fetch per boot: the reply is 32 fresh DRBG bytes
     * (four words) generated from the vault's reseeded stream, so the KEK
     * differs boot-to-boot. One RANDOM_REQ round-trip serves both the
     * format and unlock legs (single-flight, minimal IPC). Wiped after the
     * unlock leg on every path below. */
    for (i = 0; i < 32UL; i++) /* bound: 32 (seed bytes) */
        seed[i] = 0;
    if (!crypt_get_seed(seed)) {
        goto demo_fail;
    }
    u_puts("CRYPT: seed 4w\n");

    /* Provision leg (idempotent): valid header => reuse ("volume ok");
     * absent magic => vault-seeded format ("formatted"). The smoke gate
     * accepts either (union-tolerant pair, see tools/verify.sh). */
    if (blk4k_read(&st, 0, st.io) == 0 &&
        layout_parse(st.io, (unsigned long)LAYOUT_HEADER_USED,
                     &st.hdr) == 0) {
        st.hdr_valid = 1;
        crypt_wipe(st.io, CR_IO_SZ);
        reused = 1;
        u_puts("CRYPT: volume ok\n");
    } else {
        if (crypt_format(&st, seed) != 0) {
            goto demo_fail;
        }
        if (blk4k_read(&st, 0, st.io) != 0 ||
            layout_parse(st.io, (unsigned long)LAYOUT_HEADER_USED,
                         &st.hdr) != 0) {
            goto demo_fail;
        }
        st.hdr_valid = 1;
        crypt_wipe(st.io, CR_IO_SZ);
        u_puts("CRYPT: formatted\n");
    }

    /* Locked leg: no VMK yet, so even the owner open fails closed. */
    r = fs_open(&st, CR_FILE_PROBE, (unsigned long)CRYPT_QUBE,
                (unsigned long)CRYPT_TID);
    if (r != CR_LOCKED) {
        goto demo_fail;
    }
    u_puts("CRYPT: locked\n");

    /* Unlock leg: volume-password KDF -> unwrap slot 0 -> canary check.
     *
     * The KEK derives from the reboot-stable volume passphrase (see
     * crypt_boot_pass), so a volume left by a PREVIOUS boot unlocks here:
     * that is what makes the disk persistent. The "reseed" branch below is
     * now a one-time migration for volumes written by the old per-boot
     * seed scheme (unlock fails once, the volume is re-provisioned, and
     * every later boot finds "volume ok" + "unlock ok" with no reformat). */
    r = crypt_unlock(&st, seed);
    if (r != 0 && reused) {
        u_puts("CRYPT: reseed\n");
        if (crypt_format(&st, seed) != 0 ||
            blk4k_read(&st, 0, st.io) != 0 ||
            layout_parse(st.io, (unsigned long)LAYOUT_HEADER_USED,
                         &st.hdr) != 0) {
            goto demo_fail;
        }
        st.hdr_valid = 1;
        crypt_wipe(st.io, CR_IO_SZ);
        u_puts("CRYPT: formatted\n");
        r = crypt_unlock(&st, seed);
    }
    if (r != 0) {
        crypt_wipe(seed, sizeof(seed));
        goto demo_fail;
    }
    u_puts("CRYPT: unlock ok\n");

    /* Mount: superblock parse + first-fit arena rebuild. A volume written
     * by the older two-entry layout unlocks with the same password but has
     * no persistent region, so it is rewritten in the current layout once.
     * (Those volumes were re-formatted on every boot, so they hold no data
     * that this rewrite could lose.) */
    if (super_load(&st) != 0) {
        u_puts("CRYPT: relayout\n");
        if (crypt_format(&st, seed) != 0 ||
            blk4k_read(&st, 0, st.io) != 0 ||
            layout_parse(st.io, (unsigned long)LAYOUT_HEADER_USED,
                         &st.hdr) != 0) {
            crypt_wipe(seed, sizeof(seed));
            goto demo_fail;
        }
        st.hdr_valid = 1;
        crypt_wipe(st.io, CR_IO_SZ);
        if (crypt_unlock(&st, seed) != 0 || super_load(&st) != 0) {
            crypt_wipe(seed, sizeof(seed));
            goto demo_fail;
        }
    }
    crypt_wipe(seed, sizeof(seed));
    pstart = (unsigned long)st.files[0].start;

#endif /* V2_MAIN_BOOT_H */
