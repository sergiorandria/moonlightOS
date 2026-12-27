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

typedef struct
{
    uint32_t label;
    int valid;
    uint8_t key[32];
} vault_kek_t;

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

        if (tag == (unsigned long)T_CALL)
        {
            /* DENY-direct (firewall precedent, cited above): direct
             * calls never carry approval. No T_CALL form is honored. */
            u_puts("VAULT: deny\n");
            u_reply(snd, R_INVALID);
            continue;
        }

        /* RANDOM_REQ is its own tag (11), not a T_DELIVER, so it is
         * claimed here, before the deliver gate below (which would
         * silently drop it). Placed after the T_CALL arm: direct calls
         * stay DENY-direct. */
        if (n >= 2 && buf[0] == (uint64_t)RANDOM_REQ)
        {
            unsigned long req_qb;
            uint8_t hw[32];
            uint8_t mixed[32];
            uint8_t seed[V2_SEED_BYTES];
            uint64_t seed_words[V2_SEED_WORDS];
            uint64_t now;
            uint64_t service_delta;
            req_qb = sqb;
            if (req_qb != 7u)
            {
                u_reply(snd, R_DENY);
                continue;
            } /* cryptblk qube7-only */
            if (seed_cache_valid)
            {
                u_send(snd, seed_cache, V2_SEED_WORDS);
                continue;
            } /* same-boot reissue (respawned cryptblk) */
            for (i = 0; i < 32UL; i++)
            { /* bound: 32 (RANDOM buffers) */
                hw[i] = 0;
                mixed[i] = 0;
            }
            for (i = 0; i < V2_SEED_BYTES; i++) /* bound: 32 (seed bytes) */
                seed[i] = 0;
            for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 (reply words) */
                seed_words[i] = 0;
            now = u_rdtime();
            service_delta = now - rng_last_t;
            if (!vault_read_hw(hw) || !rng_mix_ok(hw, 32u, now, service_delta, mixed))
            {
                crypt_wipe(hw, sizeof(hw));
                crypt_wipe(mixed, sizeof(mixed));
                u_reply(snd, R_DENY);
                continue;
            }
            /* Production reseed: the 32B virtio-rng sample is claimed as
             * full entropy (device-RNG assumption, documented in
             * kdf_production.h); a failed reseed denies fail-closed rather
             * than continuing on a stale stream. */
            if (drbg_reseed_production(mixed, 32u, 256) != 0)
            {
                crypt_wipe(hw, sizeof(hw));
                crypt_wipe(mixed, sizeof(mixed));
                crypt_wipe(seed, sizeof(seed));
                u_reply(snd, R_DENY);
                continue;
            }
            /* R3.1: the reply IS the seed. Export 32 fresh DRBG bytes as
             * four words (the maximum one IPC message can carry); the
             * reseed above is what makes them differ boot-to-boot (the
             * same-boot cache above only reissues within one boot). A
             * generate failure denies instead of shipping a short reply
             * that cryptblk would (correctly) reject. */
            if (drbg_generate_production(seed, sizeof(seed)) != 0)
            {
                crypt_wipe(hw, sizeof(hw));
                crypt_wipe(mixed, sizeof(mixed));
                crypt_wipe(seed, sizeof(seed));
                u_reply(snd, R_DENY);
                continue;
            }
            v2_seed_bytes_to_words(seed, seed_words);
            for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 (reply words) */
                seed_cache[i] = seed_words[i];
            seed_cache_valid = 1; /* cache before send: a send-side fault
                                     * after this still reissues identically */
            rng_last_t = now;
            crypt_wipe(hw, sizeof(hw));
            crypt_wipe(mixed, sizeof(mixed));
            crypt_wipe(seed, sizeof(seed));
            u_send(snd, seed_words, V2_SEED_WORDS);
            crypt_wipe(seed_words, sizeof(seed_words)); /* SEND copied it into the kernel */
            continue;
        }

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

        if ((unsigned long)buf[1] == (unsigned long)VAULT_REWRAP)
        {
            /* Approved rewrap: broker row pins src == 3 (AdminVM), so
             * this deliver rotates only an admin-approved slot. arg0 =
             * KEK table slot, arg1 = our cap-table slot holding the
             * granted frame with the new 32B KEK (4 words, never SEND
             * words). Header writeback is Task 4 (cryptblk owns the
             * disk); the in-memory table rotates immediately. */
            unsigned long slot = (unsigned long)buf[2];
            unsigned long kekslot = (unsigned long)buf[3];
            uint8_t newkek[32];
            uint8_t salt[8];
            layout_slot_t newrec;
            unsigned long got = 0;
            int done = 0;
            for (i = 0; i < sizeof(newkek); i++) /* bound: 32 */
                newkek[i] = 0;
            for (i = 0; i < sizeof(salt); i++) /* bound: 8 */
                salt[i] = 0;
            if (slot < 8UL && keks[slot].valid && vmk_valid &&
                u_invoke(V2_INV_MAP, (long)kekslot, (long)VAULT_SCRATCH_VPN, 0) == 0)
            {
                for (i = 0; i < 4UL; i++)
                { /* bound: 4 (KEK words) */
                    if (u_invoke(V2_INV_READ, (long)VAULT_SCRATCH_VPN, (long)(newkek + i * 8UL), 0) != 0)
                        break;
                    got++;
                }
            }
            u_invoke(V2_INV_UNMAP, (long)VAULT_SCRATCH_VPN, 0, 0);
            if (got == 4UL && drbg_generate_production(salt, sizeof(salt)) == 0)
            {
                /* Fresh production-DRBG salt per wrap (fail-closed above:
                 * a catastrophic gate trip denies instead of wrapping
                 * with the zeroed salt). */
                if (slot_wrap(newkek, vmk, salt, keks[slot].label, (uint32_t)KDF_ITERS_DEFAULT, &newrec) == 0)
                {
                    /* Rotation: the slot's KEK becomes the new KEK. The
                     * fresh record stages on-stack and is wiped; its
                     * header writeback rides Task 4's cryptblk path. */
                    for (i = 0; i < 32UL; i++) /* bound: 32 (KEK bytes) */
                        keks[slot].key[i] = newkek[i];
                    done = 1;
                    slot_wipe(&newrec);
                }
            }
            crypt_wipe(newkek, sizeof(newkek));
            crypt_wipe(salt, sizeof(salt));
            if (done)
            {
                u_puts("VAULT: rewrap ok\n");
            }
            else
            {
                u_puts("VAULT: deny\n");
            }
            continue;
        }

        if ((unsigned long)buf[1] == KEYSSIGN_LIVE)
        { /* keys.sign:
           * live-traffic probe (S2 row), NOT an unwrap — print the
           * end-to-end marker, no state change, no handoff (handoff
           * runs only for VAULT_UNWRAP). Boot unlock uses rpc 7, so
           * this marker is honest. */
            u_puts("VAULT: live ok\n");
            continue;
        }

        /* VOL_FORMAT (rpc 9) and any other rpc: not ours in this task.
         * Task 4 cryptblk consumes format delivers and writes the header;
         * silent drop, no reply (no waiter on deliver paths). */
    }
}
