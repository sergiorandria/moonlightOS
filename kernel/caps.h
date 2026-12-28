/* v2 Stage 3 capabilities + memory: mint/grant/map/unmap/revoke over a
 * static frame pool, per-thread VSpaces, ELF validation/mapping.
 *
 * Pure C, no asm, no SBI: host-testable (tests/test_v2caps.c) and included
 * by kboot.c. Mirrors kernel/isabelle/V2_D.thy (max_frames = 128, max_slots =
 * 64, root-bit lineage, W^X, elf_ok/elf_map); verify.sh [2a/4] checks the
 * two bounds against these macros.
 *
 * Model notes (refinements vs the spec):
 * - Threads: fixed max (V2_CAP_THREADS); live count set at init. The spec's
 *   d_nthreads is the live count; ids >= it fail closed, same as spec.
 * - Mappings: per-thread linear table of V2_VPN_SLOTS entries keyed by vpn
 *   (spec: total function nat => ... option). MAP fails V2_ERR_OVERFLOW
 *   when the table is full (spec has no table-full case; fail-closed here).
 * - Failure codes: spec's False becomes V2_ERR_INVALID, except table-full
 *   which is V2_ERR_OVERFLOW. Guards are checked actor-first, in spec
 *   order; anything failing any step is fail-closed (no partial update).
 * - W^X: X (V2_RIGHT_X) is allowed for ELF code caps/mappings; W+X together
 *   is rejected in mint/map. v2_vm_noexec() pins the W^X invariant (no
 *   mapping may carry both W and X). v2_vm_install_rights() computes
 *   Sv39 PTE flags (R/W/X) from rights, enforcing W^X in hardware PTEs.
 *   ELF rejects W+X segments (elf_ok).
 * - Data is one abstract word per frame (mirrors fdata); read/write need
 *   cap right AND mapping right (mirrors d_write/d_read).
 */
#ifndef V2_CAPS_H
#define V2_CAPS_H

#include <stddef.h>
#include <stdint.h>

/* Frame pool bound (Task 4: 16 -> 32; S4a: 32 -> 40; shell: 40 -> 128;
 * Task 5 owns the proof impact, V2_D max_frames divergence note extended
 * there, never here).
 * Budget table (measured ELF file sizes, 2026-10-04):
 *   boot images: mem 2 + qrexec 4 + adminvm 3 + fw 3 + net 3 + vault 6 +
 *     cryptblk 9 + gui 5 = ~35 pages steady
 *   runtime: net DMA 2 + cryptblk DMA 2 + CAP 1 = 5 steady
 *   transient: key/record frames <= 2 (zeroed + revoked after use)
 *   on-demand shell: moonsh ~13 + ls/cat ~4 = ~17 (SPAWN after boot)
 *   total peak ~35 + 5 + 2 + 17 = ~59 of 127 usable (frame 0 stays
 *   kernel-reserved). 40 frames (39 usable) fit boot alone but CANNOT fit
 *   an on-demand moonsh spawn afterwards: the 128 bump is required for
 *   the shell to function, and replaces the reverted lazy-spawn
 *   experiment (single strategy: measured bump, not lazy + bump).
 *
 * 2026-11-11: 128 -> 256 (1 MiB), because the table above is stale against
 * the boot the kernel actually performs. Measured on the live system (the
 * shell's `mem`): 107 of 127 frames are in use at the prompt, i.e. 20 free
 * with no image left for anything to spawn. The Linux personality made the
 * gap visible: native.elf (a static-PIE musl binary) needs ~20 image pages
 * (its BSS alone is 34 KiB) plus LIN_STACK_PAGES = 4, so `linux 11` failed
 * in frame_alloc while `linux 5` (13 KiB demo) still fit. 256 leaves ~148
 * free at the prompt - enough for one real foreign image AND a heap on top
 * of it - and keeps every window's 64 pages physically reachable.
 * 256x4K = 1M still fits the 0x81600000 window trivially: it ends at
 * 0x81700000, a full MiB below GUI_SURF_PHYS (0x81800000), and inside the
 * l0_frames identity map (512 pages). Both are _Static_assert'ed in vm.c.
 * Cap slots 32 -> 64 alongside: full boot + shell spawn address more
 * live caps (per-thread data-plane + QX grants); 64 keeps every table
 * sparse. BSS impact ~29KB total (caps 11x64 + fdata 128 + vm 11x32).
 * The model is replayed at the same 128/64 bounds: kernel/isabelle/V2_D.thy
 * pins max_frames = 128 and max_slots = 64, `init_dstate` installs
 * min(max_frames, max_slots) roots like v2_caps_init, and verify.sh [2a/4]
 * fails if either constant drifts from these macros. That bridges the
 * bounds only; the host tests (test_v2caps/test_elf/test_frames) still cover
 * the MECHANISM, not a full refinement proof.
 * The LFB is MMIO-leaf range (l0_guifb, never pool frames). */
#define V2_FRAMES_MAX 256
#define V2_CAP_SLOTS 64
/* R1.9/S10: a QX-only capability (the qube-cross gate bit) names NO frame.
 * v2_cap_ok accepts this sentinel obj only for a QX-only cap, so a boot-granted
 * QX right is a valid capability rather than a frame reference. Never used as
 * a frame id anywhere (frame_teardown_owned already no-ops on obj >= TOTAL). */
#define V2_QX_OBJ ((unsigned long)V2_FRAMES_MAX)
/* FDE growth (Task 3): 8 -> 10 threads (vault tid 8, cryptblk tid 9).
 * S4a growth: 10 -> 11 threads (gui tid 10).
 * S6 app growth: 11 -> 20 threads; staged-service growth: 20 -> 24
 * (qrexec/adminvm/firewall join the boot catalog at tids 3/4/5,
 * console/tty move to 20/21; proof replay in the Isabelle theories). Applications are separate ELF
 * compartments now, not functions inside the display server, and the boot
 * catalog leaves tids 11..19 free for them (NTHREADS in kinternal.h).
 * Page tables (root_pt_t/l1_t/l0_u_t/l0_stack), qube_of[], u_sp[] and the
 * thread table all size with this; NTHREADS must stay <= here (enforced by
 * _Static_assert at the NTHREADS definition). */
#define V2_CAP_THREADS 24
/* Per-thread user-VM window: V2_VPN_SLOTS pages starting at V2_U_END
 * (l1_t[t][8], a 2 MB megapage, holds up to 512). It was 32 (128 KB) and the
 * shipping shell outgrew it: moonsh is 4 PT_LOAD segments (text 68 K +
 * rodata 15 K + data + 43 K bss) = 33 pages, and the kernel refused to
 * spawn it ("[spawn] shell ELF FAIL; parked"). 64 pages = 256 KB leaves
 * headroom for the shell and for one embedded initrd-sized image without
 * touching the 2 MB window.
 *
 * Everything that sizes from this is derived (vm[][] table, teardown and
 * fork/exec scratch arrays, the ELF plan's bounds), so raising it costs
 * 11 threads x 32 extra slots and needs no other edit. */
#define V2_VPN_SLOTS 64

#define V2_RIGHT_R 0x1UL
#define V2_RIGHT_W 0x2UL
#define V2_RIGHT_X 0x4UL
#define V2_RIGHT_RW (V2_RIGHT_R | V2_RIGHT_W)
/* QX (qube-cross): IPC gate bit only, never a memory right. Identical
 * value to V2_RIGHT_QX in kernel/qube.h (both headers define 0x8UL;
 * test_qlabels asserts the value). Masked out before any PTE computation. */
#define V2_RIGHT_QX 0x8UL

/* Error codes share ipc.h values (V2_OK/V2_ERR_INVALID/V2_ERR_OVERFLOW)
 * so kboot.c has one convention. */
#ifndef V2_OK
#define V2_OK 0
#define V2_ERR_INVALID (-1)
#define V2_ERR_OVERFLOW (-2)
#endif

typedef struct
{
    int valid;
    unsigned long obj;    /* frame id (< V2_FRAMES_MAX) */
    unsigned long rights; /* subset of {R,W,X}; W^X enforced */
    int root;             /* single-level lineage: init roots only */
} v2_capslot_t;

typedef struct
{
    int valid;
    unsigned long vpn;
    unsigned long frame;
    unsigned long rights; /* copied from the mapping cap (X allowed, W^X enforced) */
} v2_mapslot_t;

typedef struct
{
    v2_capslot_t caps[V2_CAP_THREADS][V2_CAP_SLOTS];
    uint64_t fdata[V2_FRAMES_MAX];
    v2_mapslot_t vm[V2_CAP_THREADS][V2_VPN_SLOTS];
    unsigned long nthreads;
} v2_caps_t;

typedef struct
{
    unsigned long vpn;
    unsigned long len;
    int write;
    int exec;
} v2_phdr_t;

#define V2_PHDRS_MAX 4
#define V2_SEG_LEN_MAX 512

/* Cap is well-formed: object in range, rights subset of {R,W,X,QX}, W^X enforced.
 * QX is an IPC-gate bit only (never installed in a PTE; v2_map rejects it). */

/* Rights masks for clarity */
#define V2_RIGHT_MEM_MASK 0x7UL         /* R|W|X (memory rights only) */
#define V2_RIGHT_IPC_GATE (V2_RIGHT_QX) /* cross-qube IPC gate */
#define V2_RIGHT_ALL_MASK 0xFUL         /* R|W|X|QX (all rights) */

/* Range validation: maximum span for overflow-safe checks */
#define V2_MAX_RANGE_WORDS 262144UL /* 2MB max span (safety limit for u_copy) */

#include "caps_core.h"

#include "caps_mint.h"

#include "caps_map.h"

#include "caps_revoke.h"

#include "caps_data.h"

#include "caps_elf.h"

/* Physical base of the frame pool (QEMU virt: 256M RAM at 0x80000000, free
 * region above the image). Frame f lives at V2_FRAME_PHYS_BASE + f*4096.
 * 0x81600000: Task 1.1 moved it off 0x81000000, which is now the private
 * per-thread stack region (kernel/stack_layout.h). */
#ifndef V2_FRAME_PHYS_BASE
#define V2_FRAME_PHYS_BASE 0x81600000UL
#endif

/* Frame pool hooks implemented by the kernel (kboot.c), consumed by the
 * ELF loader. frame_alloc_slot: allocate a zeroed frame owned by `tid`
 * and mint a RW cap to it in tid's table; returns the cap slot (>= 0) or
 * a negative V2_ERR_*. frame_release: zero a frame and return it to the
 * pool (no-op on frame 0 / already-free frames). The caller is
 * responsible for dropping every cap and mapping first. */
int frame_alloc_slot(v2_caps_t *caps, unsigned long tid);
void frame_release(unsigned long frame);

#endif /* V2_CAPS_H */
