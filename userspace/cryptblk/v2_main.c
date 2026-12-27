/* userspace/cryptblk/v2_main.c - FDE cryptblk ELF (U-mode, Task 4).
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (cryptblk/cryptblk_start.S) which sets gp and calls cryptblk_main.
 *
 * Role: the ONLY qube with blk MMIO + IRQ (tid 9, U-leaf at BLK_UVA);
 * sector AEAD under the volume key (VMK); a minimal label-checked FS;
 * two views: /dev/blk0 (raw ciphertext, any label) and the file tree
 * (plaintext post-unlock, owner-label only).
 *
 * Addressed-EP protocol handled here (received on EP9; all messages <= V2_MSG_MAX = 4 words):
 *   T_CALL [1, op, a, b]  any QX-holding qube -> cryptblk (direct FS ops:
 *     CR_FS_OPEN/READ/WRITE/CLOSE/STAT/BLK0 on the fixed demo files;
 *     data moves one 8-byte word per reply — block-granular FS over
 *     4-word IPC. Owner-label checks gate every op; unknown ops get
 *     INVALID. This is the DIRECT path: no qrexec approval, the stamp +
 *     owner check is the authorization.)
 *   T_DELIVER [5, 9, 0, 0] qrexec -> cryptblk (approved vol.format:
 *     format-if-absent, silent when the volume exists)
 *   T_KEY [8, slot, 0, 0]  vault -> cryptblk (keyless notice: the VMK
 *     waits in the granted frame at CRYPT_KEY_SLOT, never in SEND words)
 *   T_KEY_ACK [10, slot, 0, 0] cryptblk -> vault (handoff ack)
 *   reply [0, ...] = OK (+ payload), [-1] = INVALID
 *
 * Boot demo (self-contained, single-flight, net-phase2 precedent): the
 * ELF brings up its OWN driver + disk, requests the vault RANDOM service
 * (RANDOM_REQ on EP8; four seed words back from vault qube6 on EP9 —
 * rendezvous queues + blocks until the vault serves), derives the KEK
 * from the reboot-stable volume password (see crypt_boot_pass), and
 * prints the CRYPT: markers. The vault-mediated T_KEY release path
 * below (key_consume) is the production shape — same grant slot, same ack
 * tag, same canary check — reached via AdminVM-attended flows, not at boot.
 * Single-flight is structural: one request in flight (driver), one RECV
 * per service-loop iteration, no state held across iterations except the
 * VMK + mounted superblock.
 *
 * Persistence / seed honesty (R3.1): the volume is wrapped under a
 * reboot-stable development passphrase (PBKDF2 over the per-volume header
 * salt at KDF_ITERS_DEFAULT, 600K, OWASP 2023) precisely so a volume
 * written by one boot can be unwrapped by the next — a per-boot KEK made
 * every boot reformat the disk, so nothing could ever persist. The vault
 * seed (32 fresh DRBG bytes, four reply words) still reseeds the format
 * DRBG, so salts and VMKs stay fresh per format; a reply shorter than
 * four words is rejected fail-closed. DEV TRADE-OFF: a compiled-in
 * passphrase lets an offline holder of the image mount it; production
 * swaps in a user-entered unlock or a vault-held long-term KEK without
 * touching the on-disk format. The vault-mediated T_KEY path (a per-boot
 * VMK grant) remains the attended shape. Format folds rdtime into the
 * production DRBG (fresh salt/VMK per format).
 *
 * Sector layout (4K sectors; disk 256M = 65536 sectors of 512B LBA):
 *   0..1 header (HEADER_SECTORS; USED bytes 568 all in sector 0)
 *   2    canary (full-sector AEAD under VMK: proves the key post-load)
 *   3    superblock (AEAD: magic + 2 file entries incl. extents)
 *   5    scratch (wrong-key leg; rewritten clean afterwards)
 *   8..63 alloc arena (first-fit via layout_alloc; probe takes first fit)
 *   32768+ tag region (TAG_BASE + sector/256, slot sector%256)
 * Sector AEAD: nonce "SECT" || u64-LE sector, AD "SECTOR" || u64-LE
 * sector. Tag mismatch on read => EIO + zeroed buffer, never partial
 * plaintext. Data sector first, tag sector second (crash between =
 * mismatch = detected, never silent).
 *
 * Single-DRBG-owner rule (kdf_production.h): this TU defines
 * CRYPT_DRBG_DEFINE and is the only owner of the production DRBG state in
 * this ELF (cryptblk_start.S is asm; ChaCha20 stream with entropy
 * accounting, fail-closed on exhaustion). All key-bearing locals and one-shot buffers are crypt_wipe'd on
 * every exit path. All loops carry bounds. State is stack-local except
 * the DMA frames (capability-held, RW, never X); string literals are
 * private rodata (U-mapped). W^X intact (linker script unchanged).
 */
#define CRYPT_DRBG_DEFINE
#include <stdint.h>

#include "services/ipc_protocol.h"
#include "services/seed_handoff.h"
#include "../../kernel/qube.h"
#include "../crypt/aead.h"
#include "../crypt/kdf_production.h"
#include "layout.h"
#include "slot.h"
#include "services/v2_uabi.h" /* syscall numbers, DMA descriptor, ecall stubs */

#include "v2_main_defs.h"
#include "v2_main_seed.h"
#include "v2_main_blk.h"
#include "v2_main_volume.h"
#include "v2_main_fs.h"
#include "v2_main_disk.h"

/* Fail-closed demo abort: report, deny crypto data ops, and fall through to
 * the service loop. Every demo failure jumps to the `demo_fail` label, which
 * wipes the seed and calls this. Parking here used to wedge the boot liveness
 * probe (the shell waits for every service's pong before it prints its
 * prompt), so one transient block-I/O error took the whole appliance UI down
 * with it. The service still answers MSG_PING and refuses crypto ops
 * (vmk_valid = 0), while the smoke gate fails on the missing demo markers and
 * on this line. */
static void cr_demo_fail(crypt_state_t *st)
{
    u_puts("CRYPT: demo fail\n");
    if (st)
    {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        st->hdr_valid = 0;
    }
}

void cryptblk_main(void)
{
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

demo_fail:
    crypt_wipe(seed, sizeof(seed));
    cr_demo_fail(&st);

svc_loop:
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
}
