/*
 * v2_main_state.h - explicit crypt state field initialization and driver bring-up.
 *
 * Verbatim split from cryptblk/v2_main.c; included only inside cryptblk_main in v2_main.c. Not standalone: uses cryptblk_main locals.
 */
#ifndef CRYPTBLK_MAIN_STATE_H
#define CRYPTBLK_MAIN_STATE_H

    /* Explicit field init: `= {0}` on this multi-KB struct would emit a
     * memset call, which does not exist freestanding (-nostdlib). */
    crypt_state_t st;
    uint8_t seed[32];
    unsigned long i;
    unsigned long f;
    long r;
    long fd;
    unsigned long pstart;
    unsigned long ts;
    unsigned long tslot;
    unsigned long io_before;
    int diff;
    int reused = 0;

    st.regs = 0;
    st.slot_q = -1;
    st.slot_d = -1;
    st.capacity = 0;
    st.expect_used = 0;
    st.disk_io = 0;
    for (i = 0; i < 32UL; i++) /* bound: 32 (VMK bytes) */
        st.vmk[i] = 0;
    st.vmk_valid = 0;
    crypt_wipe(&st.hdr, sizeof(st.hdr));
    st.hdr_valid = 0;
    st.nfiles = 0;
    for (f = 0; f < 3UL; f++) { /* bound: 3 (file entries) */
        st.files[f].owner = 0;
        st.files[f].start = 0;
        st.files[f].len = 0;
    }
    st.cache_sec = 0;
    st.cache_valid = 0;
    st.cache_dirty = 0;
    st.io = cr_io;
    for (f = 0; f < CR_FDS_MAX; f++) { /* bound: CR_FDS_MAX */
        st.fds[f].valid = 0;
        st.fds[f].ino = 0;
        st.fds[f].owner_tid = 0;
        st.fds[f].owner_qube = 0;
        st.fds[f].off = 0;
    }

    u_puts("CRYPT: up\n");
    blk_bringup(&st);

#endif /* CRYPTBLK_MAIN_STATE_H */
