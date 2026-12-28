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

#include "v2_main_boot.h"

#include "v2_main_probe.h"

demo_fail:
    crypt_wipe(seed, sizeof(seed));
    cr_demo_fail(&st);

svc_loop:
#include "v2_main_svc.h"
}
