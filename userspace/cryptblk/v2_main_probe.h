/*
 * v2_main_probe.h - boot demo RW, wrong-key, leak and no-volume probes.
 *
 * Verbatim body fragment from v2_main.c; included inside cryptblk_main()
 * at the matching site so the preprocessed token stream is unchanged.
 */
#ifndef V2_MAIN_PROBE_H
#define V2_MAIN_PROBE_H

    /* RW leg: write + readback of the probe file, plus the ciphertext
     * pin (raw sector bytes must differ from the plaintext). */
    for (i = 0; i < 4096UL; i++) /* bound: 4096 */
        st.io[i] = probe_byte(i);
    fd = fs_open(&st, CR_FILE_PROBE, (unsigned long)CRYPT_QUBE,
                 (unsigned long)CRYPT_TID);
    if (fd < 0) {
        goto demo_fail;
    }
    if (fs_write_sec(&st, (unsigned long)fd, (unsigned long)CRYPT_TID,
                     pstart, st.io) != 0) {
        goto demo_fail;
    }
    if (fs_read_sec(&st, (unsigned long)fd, (unsigned long)CRYPT_TID,
                    pstart, st.io) != 0) {
        goto demo_fail;
    }
    for (i = 0; i < 4096UL; i++) { /* bound: 4096 */
        if (st.io[i] != probe_byte(i)) {
            goto demo_fail;
        }
    }
    if (fs_close(&st, (unsigned long)fd, (unsigned long)CRYPT_TID) != 0) {
        goto demo_fail;
    }
    if (blk4k_read(&st, pstart, st.io) != 0) {
        goto demo_fail;
    }
    diff = 0;
    for (i = 0; i < 64UL; i++) { /* bound: 64 (ciphertext sample) */
        if (st.io[i] != probe_byte(i)) {
            diff = 1;
            break;
        }
    }
    crypt_wipe(st.io, CR_IO_SZ);
    if (!diff) {
        goto demo_fail;
    }
    u_puts("CRYPT: rw ok\n");

    /* Wrong-key leg: tamper one tag byte of the scratch sector; the
     * read must fail EIO with a zeroed buffer. The tag is rewritten
     * clean afterwards (scratch hygiene for later runs). */
    for (i = 0; i < 4096UL; i++) /* bound: 4096 */
        st.io[i] = probe_byte(i);
    if (sec_write(&st, CR_SCRATCH_SEC, st.io) != 0) {
        goto demo_fail;
    }
    if (sec_tag_loc(&st, CR_SCRATCH_SEC, &ts, &tslot) != 0) {
        goto demo_fail;
    }
    if (blk4k_read(&st, ts, st.io) != 0) {
        goto demo_fail;
    }
    st.io[tslot * 16UL] ^= 1;
    if (blk4k_write(&st, ts, st.io) != 0) {
        goto demo_fail;
    }
    r = sec_read(&st, CR_SCRATCH_SEC, st.io);
    if (r != CR_EIO) {
        goto demo_fail;
    }
    for (i = 0; i < 4096UL; i++) { /* bound: 4096 */
        if (st.io[i] != 0) {
            goto demo_fail;
        }
    }
    for (i = 0; i < 4096UL; i++) /* bound: 4096 */
        st.io[i] = probe_byte(i);
    if (sec_write(&st, CR_SCRATCH_SEC, st.io) != 0) {
        goto demo_fail;
    }
    crypt_wipe(st.io, CR_IO_SZ);
    u_puts("CRYPT: wrong-key denied\n");

    /* Leak leg: a stamped non-owner open gets NOTFOUND with no disk I/O
     * (the counter pins the no-I/O property, not just the code). */
    io_before = st.disk_io;
    r = fs_open(&st, CR_FILE_PROBE, 0UL, 0UL);
    if (r != CR_NOTFOUND) {
        goto demo_fail;
    }
    if (st.disk_io != io_before) {
        goto demo_fail;
    }
    u_puts("CRYPT: leak denied\n");

    /* No-volume leg: RAM-shadow corrupt-header parse (never touches the
     * live disk). Garbage must reject. */
    {
        vol_header_t junk;
        for (i = 0; i < 568UL; i++) /* bound: 568 (header USED bytes) */
            st.io[i] = 0xA5;
        if (layout_parse(st.io, 568UL, &junk) == 0) {
            goto demo_fail;
        }
        crypt_wipe(&junk, sizeof(junk));
        crypt_wipe(st.io, CR_IO_SZ);
    }
    u_puts("CRYPT: no volume\n");
    goto svc_loop;

#endif /* V2_MAIN_PROBE_H */
