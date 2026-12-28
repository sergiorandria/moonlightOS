/* userspace/vault/v2_main.c - FDE vault ELF (U-mode, Task 3).
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (vault/vault_start.S) which sets gp and calls vault_main.
 *
 * Role: holds KEKs + the VMK in memory only; unwraps slots, never touches
 * disk frames. Boot state is a zeroed KEK table (8 slots: label+key, none
 * valid) and an empty VMK slot (invalid until format/unlock, Task 4+).
 *
 * Addressed-EP protocol handled here (received on EP8; all messages <= V2_MSG_MAX = 4 words):
 *   T_CALL    [1, rpc, arg0, arg1]  any -> vault (ALWAYS INVALID, see below)
 *   T_DELIVER [5, 7, slot, recslot] qrexec -> vault (approved unwrap)
 *   T_DELIVER [5, 8, slot, kekslot] qrexec -> vault (approved rewrap)
 *   T_DELIVER [5, 9, ...]           qrexec -> vault (vol.format: IGNORED here;
 *                                   Task 4 cryptblk consumes it and writes
 *                                   the header; vault only supplies the fresh
 *                                   VMK through the T_KEY handoff)
 *   T_KEY     [8, slot, 0, 0]       vault -> cryptblk (keyless notice)
 *   T_KEY_ACK [10, slot, 0, 0]      cryptblk -> vault (handoff ack)
 *   RANDOM_REQ [11, nonce, 0, 0]    cryptblk -> vault (entropy reseed + seed)
 *   reply     [w0, w1, w2, w3] = 32 fresh DRBG seed bytes (LE),
 *             or a one-word [-1] = INVALID/DENY on failure
 *
 * RANDOM arm (Task 3 / R3.1): cryptblk-qube7-only (sqb != 7 -> [-1] DENY,
 * GUI qube0-only precedent); the 32B device sample is mixed with
 * rdtime + service-delta via rng_mix_ok and reseeds the DRBG. The four
 * reply words are then generated from that reseeded DRBG, so every boot's
 * seed (and therefore the volume KEK) differs. Short reads, reseed and
 * generate failures also DENY, fail-closed; cryptblk rejects anything
 * shorter than four words.
 *
 * DENY-direct discipline (same as the S3 firewall, userspace/firewall/
 * v2_main.c: direct T_CALLs never carry approval, so every T_CALL gets
 * INVALID, forcing clients through the qrexec ASK path). A deliver is
 * honored only from the kernel-stamped sender_qube == QREXEC_QUBE (2):
 * approval provenance is the stamp, never client bytes. The original
 * requester is pinned by the qrexec row, not by the deliver (T_DELIVER
 * carries no src, same as the firewall's net.send path): rpc 7 rows pin
 * src == 0, rpc 8/9 rows pin src == 3.
 *
 * T_KEY handoff (pinned Task 3, reviewer checks): the 256-bit VMK never
 * travels in SEND words (4-word messages cannot hold it, and two-message
 * splits double rendezvous races). Instead vault PT_ALLOCs a frame, WRITEs
 * the 4 words via 4x V2_INV_WRITE, MINTs an R-only copy, GRANTs it to the
 * cryptblk tid, then SENDs the keyless [T_KEY, slot, 0, 0] notice.
 * Cryptblk MAPs + READs the 4 words (kputs-free path, Task 6 grep-gate),
 * SENDs [T_KEY_ACK, slot, 0, 0]; vault then zero-wipes the frame, UNMAPs
 * and REVOKEs it. Audit records the release event only, never key bytes.
 * The handoff helper below is print-free by construction (Task 6 greps
 * for puts inside it); the caller prints the release audit line after.
 *
 * Rewrap: the new KEK arrives identically via a granted frame (vault MAPs
 * the sender-named slot and READs 4 words), never via SEND words. The
 * rewrapped record's header writeback is Task 4 (cryptblk owns the disk);
 * the in-memory KEK table rotates immediately.
 *
 * Single-DRBG-owner rule (kdf_production.h): this TU defines
 * CRYPT_DRBG_DEFINE and is the only owner of the DRBG state in this ELF
 * (vault_start.S is asm). Fresh drbg_generate_production bytes salt every
 * rewrap (production ChaCha20 DRBG with entropy accounting: reseed
 * failures and the catastrophic gate deny the operation fail-closed).
 *
 * All key-bearing locals and one-shot buffers are crypt_wipe'd on every
 * exit path (handlers funnel to a single exit to keep the wipe sites
 * few). All loops carry bounds. State is stack-local; string literals
 * are private rodata (U-mapped).
 */
#define CRYPT_DRBG_DEFINE
#include <stdint.h>

#include "services/ipc_protocol.h"
#include "services/seed_handoff.h"
#include "../../kernel/qube.h"
#include "../crypt/kdf_production.h"
#include "../cryptblk/slot.h"
#include "rng_mix.h"
#include "rng_scan.h"
#include "services/v2_uabi.h" /* syscall numbers, DMA descriptor, ecall stubs */

#include "v2_main_defs.h"
#include "v2_main_rng.h"
#include "v2_main_key.h"

#include "v2_main_types.h"

void vault_main(void)
{
    /* Explicit wipe loops at boot: `= {0}` on this struct array would
     * emit a memset call, which does not exist freestanding (-nostdlib). */
    vault_kek_t keks[8];
    uint8_t vmk[32];
    int vmk_valid = 0;
    unsigned long i;
    unsigned long j;
    for (i = 0; i < 8UL; i++)
    { /* bound: 8 (KEK slots) */
        keks[i].label = 0;
        keks[i].valid = 0;
        for (j = 0; j < 32UL; j++) /* bound: 32 (KEK bytes) */
            keks[i].key[j] = 0;
    }
    for (i = 0; i < 32UL; i++) /* bound: 32 (VMK bytes) */
        vmk[i] = 0;

    rng_last_t = u_rdtime();
    if (!vault_rng_bind())
        u_park();
    u_puts("RNG: up\n");
    u_puts("VAULT: up\n");

    for (;;)
    { /* bound: inf - service loop */
        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        unsigned long tag;
        long n = u_recv(8, buf, 4, &snd, &sqb, &ovf);

        if (n < 1)
        {
            u_reply(snd, R_INVALID);
            continue;
        }
        tag = (unsigned long)buf[0];

        if (tag == (unsigned long)MSG_PING)
        {
            /* Liveness probe: one-word pong so the boot prober can prove
             * this service runs and serves IPC. Not a T_CALL (those are
             * DENY-direct) and no vault state is touched. */
            u_reply(snd, (long)MSG_PONG);
            continue;
        }

#include "v2_main_call.h"

#include "v2_main_random.h"

#include "v2_main_entropy.h"

#include "v2_main_unwrap.h"

#include "v2_main_rewrap.h"

#include "v2_main_live.h"
    }
}
