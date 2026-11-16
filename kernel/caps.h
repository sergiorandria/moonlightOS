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
 * S6 app growth: 11 -> 20 threads. Applications are separate ELF
 * compartments now, not functions inside the display server, and the boot
 * catalog leaves tids 11..19 free for them (NTHREADS in kinternal.h).
 * Page tables (root_pt_t/l1_t/l0_u_t/l0_stack), qube_of[], u_sp[] and the
 * thread table all size with this; NTHREADS must stay <= here (enforced by
 * _Static_assert at the NTHREADS definition). */
#define V2_CAP_THREADS 20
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

static inline int v2_cap_ok(unsigned long obj, unsigned long rights)
{
    if (rights & ~(V2_RIGHT_R | V2_RIGHT_W | V2_RIGHT_X | V2_RIGHT_QX))
        return 0;
    if ((rights & V2_RIGHT_W) && (rights & V2_RIGHT_X))
        return 0; /* W^X: never both write and execute */
    if (obj >= (unsigned long)V2_FRAMES_MAX)
    {
        /* Only a QX-only cap may carry the no-frame sentinel; every other
         * out-of-range obj is not a capability (the frame-id path). */
        return (rights & (V2_RIGHT_R | V2_RIGHT_W | V2_RIGHT_X)) == 0 && (rights & V2_RIGHT_QX) != 0 ? 1 : 0;
    }
    return 1;
}

static inline int v2_cap_holder_ok(const v2_caps_t *st, unsigned long t)
{
    return st && t < st->nthreads && st->nthreads <= (unsigned long)V2_CAP_THREADS;
}

static inline int v2_has_cap(const v2_caps_t *st, unsigned long t, unsigned long s)
{
    const v2_capslot_t *c;
    if (!v2_cap_holder_ok(st, t))
        return 0;
    if (s >= (unsigned long)V2_CAP_SLOTS)
        return 0;
    c = &st->caps[t][s];
    return c->valid && v2_cap_ok(c->obj, c->rights);
}

/* Find a mapping for (t, vpn). Returns index or -1. bound: V2_VPN_SLOTS. */
static inline int v2_vm_find(const v2_caps_t *st, unsigned long t, unsigned long vpn)
{
    int i;
    if (!v2_cap_holder_ok(st, t))
        return -1;
    for (i = 0; i < V2_VPN_SLOTS; i++)
        if (st->vm[t][i].valid && st->vm[t][i].vpn == vpn)
            return i;
    return -1;
}

/* Init: thread 0 gets root caps on every frame (the mem_server); every
 * other table is empty; data is zero; no mappings. Mirrors init_dstate. */
static inline void v2_caps_init(v2_caps_t *st, unsigned long nthreads)
{
    unsigned long t;
    int i;
    if (!st)
        return;
    if (nthreads < 1)
        nthreads = 1;
    if (nthreads > (unsigned long)V2_CAP_THREADS)
        nthreads = (unsigned long)V2_CAP_THREADS;
    st->nthreads = nthreads;
    for (t = 0; t < (unsigned long)V2_CAP_THREADS; t++)
    {
        for (i = 0; i < V2_CAP_SLOTS; i++)
        {
            st->caps[t][i].valid = 0;
            st->caps[t][i].obj = 0;
            st->caps[t][i].rights = 0;
            st->caps[t][i].root = 0;
        }
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            st->vm[t][i].valid = 0;
            st->vm[t][i].vpn = 0;
            st->vm[t][i].frame = 0;
            st->vm[t][i].rights = 0;
        }
    }
    for (i = 0; i < V2_FRAMES_MAX; i++) /* bound: V2_FRAMES_MAX */
        st->fdata[i] = 0;
    for (i = 0; i < V2_FRAMES_MAX && i < V2_CAP_SLOTS; i++)
    { /* bound: min(FRAMES_MAX, CAP_SLOTS) */
        /* Init roots: thread 0 holds a root cap on every frame the table
         * can name (the first V2_CAP_SLOTS frames). */
        st->caps[0][i].valid = 1;
        st->caps[0][i].obj = (unsigned long)i;
        st->caps[0][i].rights = V2_RIGHT_RW;
        st->caps[0][i].root = 1;
    }
}

/* MINT t src rights dst: attenuate own cap into an empty slot of the same
 * table. Copies never inherit the root bit. Mirrors d_mint.
 * Rights may include X (for ELF code caps) or QX (IPC cross-qube grant);
 * W^X is enforced: no W+X together. QX attenuates via the subset check. */
static inline int v2_mint(v2_caps_t *st, unsigned long t, unsigned long src, unsigned long rights, unsigned long dst)
{
    const v2_capslot_t *c;
    if (!st || !v2_has_cap(st, t, src))
        return V2_ERR_INVALID;
    c = &st->caps[t][src];
    if ((rights & ~c->rights) != 0)
        return V2_ERR_INVALID;
    if (rights & ~(V2_RIGHT_R | V2_RIGHT_W | V2_RIGHT_X | V2_RIGHT_QX))
        return V2_ERR_INVALID;
    if ((rights & V2_RIGHT_W) && (rights & V2_RIGHT_X))
        return V2_ERR_INVALID; /* W^X: no write+execute together */
    if (dst >= (unsigned long)V2_CAP_SLOTS)
        return V2_ERR_INVALID;
    if (st->caps[t][dst].valid)
        return V2_ERR_INVALID;
    st->caps[t][dst].valid = 1;
    st->caps[t][dst].obj = c->obj;
    st->caps[t][dst].rights = rights;
    st->caps[t][dst].root = 0;
    return V2_OK;
}

/* GRANT from slot to dst_slot: copy a valid cap cross-thread (same rights,
 * root bit cleared; QX flows through verbatim so a holder can delegate the
 * cross-qube grant — attenuation happens at MINT time). The only op that
 * grows another thread. Mirrors d_grant. */
static inline int v2_grant(v2_caps_t *st, unsigned long from, unsigned long slot, unsigned long to, unsigned long dst)
{
    const v2_capslot_t *c;
    if (!st || !v2_has_cap(st, from, slot))
        return V2_ERR_INVALID;
    if (!v2_cap_holder_ok(st, to))
        return V2_ERR_INVALID;
    if (dst >= (unsigned long)V2_CAP_SLOTS)
        return V2_ERR_INVALID;
    if (st->caps[to][dst].valid)
        return V2_ERR_INVALID;
    c = &st->caps[from][slot];
    st->caps[to][dst].valid = 1;
    st->caps[to][dst].obj = c->obj;
    st->caps[to][dst].rights = c->rights;
    st->caps[to][dst].root = 0;
    return V2_OK;
}

/* GRANT with a kernel-chosen destination slot (V2_GRANT_ANY): the first free
 * slot in `to`'s table, returned as the slot index. Pinned destination slots
 * are only free while the receiver's image stays small - every ELF page takes
 * a cap slot from 0 upward, so a constant like slot 8 silently became a code
 * page once the service grew (the `wget` payload grant failed exactly that
 * way). A sender that cannot see the receiver's table must use this.
 * Returns the slot (>= 0) or V2_ERR_*. */
static inline int v2_grant_any(v2_caps_t *st, unsigned long from, unsigned long slot, unsigned long to)
{
    const v2_capslot_t *c;
    int i;
    if (!st || !v2_has_cap(st, from, slot))
        return V2_ERR_INVALID;
    if (!v2_cap_holder_ok(st, to))
        return V2_ERR_INVALID;
    c = &st->caps[from][slot];
    for (i = 0; i < V2_CAP_SLOTS; i++)
    { /* bound: V2_CAP_SLOTS */
        if (!st->caps[to][i].valid)
        {
            st->caps[to][i].valid = 1;
            st->caps[to][i].obj = c->obj;
            st->caps[to][i].rights = c->rights;
            st->caps[to][i].root = 0;
            return i;
        }
    }
    return V2_ERR_OVERFLOW;
}

/* MAP t slot vpn: map the frame through a valid cap. Mapping rights = cap
 * rights (X allowed for ELF code, W^X enforced). Mirrors d_map. */
static inline int v2_map(v2_caps_t *st, unsigned long t, unsigned long slot, unsigned long vpn)
{
    const v2_capslot_t *c;
    int i;
    if (!st || !v2_has_cap(st, t, slot))
        return V2_ERR_INVALID;
    if (v2_vm_find(st, t, vpn) >= 0)
        return V2_ERR_INVALID;
    c = &st->caps[t][slot];
    if (c->rights & V2_RIGHT_QX)
        return V2_ERR_INVALID; /* QX is an IPC-gate bit, never a memory right */
    if ((c->rights & V2_RIGHT_W) && (c->rights & V2_RIGHT_X))
        return V2_ERR_INVALID; /* W^X: mapping cannot be both writable and executable */
    for (i = 0; i < V2_VPN_SLOTS; i++)
    {
        if (!st->vm[t][i].valid)
        {
            st->vm[t][i].valid = 1;
            st->vm[t][i].vpn = vpn;
            st->vm[t][i].frame = c->obj;
            st->vm[t][i].rights = c->rights;
            return V2_OK;
        }
    }
    return V2_ERR_OVERFLOW;
}

/* UNMAP t vpn: drop one mapping. Mirrors d_unmap (absent mapping is an
 * error, fail-closed). */
static inline int v2_unmap(v2_caps_t *st, unsigned long t, unsigned long vpn)
{
    int i = v2_vm_find(st, t, vpn);
    if (!st || i < 0)
        return V2_ERR_INVALID;
    st->vm[t][i].valid = 0;
    return V2_OK;
}

/* Compute Sv39 PTE flags from mapping rights (W^X enforced by model).
 * Returns flags suitable for PTE: U|A|D|R|W|X as appropriate.
 * W^X is enforced: if both W and X are set, X is dropped (should not happen if model is correct). */
static inline unsigned long v2_vm_install_rights(unsigned long rights)
{
    unsigned long flags = 0;
    rights &= 0x7UL; /* mask: QX never reaches hardware flags */
    if (rights & V2_RIGHT_R)
        flags |= 1UL << 1; /* PTE_R */
    if (rights & V2_RIGHT_W)
        flags |= (1UL << 2) | (1UL << 3); /* PTE_W | PTE_D */
    if ((rights & V2_RIGHT_X) && !(rights & V2_RIGHT_W))
        flags |= 1UL << 4;            /* PTE_X (only if not W) */
    flags |= (1UL << 0) | (1UL << 6); /* PTE_V | PTE_A (valid + accessed) */
    return flags;
}

/* Kernel-authority core of REVOKE: destroy every non-root cap to frame f
 * and every mapping of f, system-wide, with no actor check. Used by the
 * actor-checked v2_revoke below and by kernel-driven teardown (qube
 * destroy, exec, failed ELF load), where the kernel is the authority.
 * bound: threads x (slots + vpn slots). */
static inline void v2_revoke_frame(v2_caps_t *st, unsigned long f)
{
    unsigned long u;
    int i;
    if (!st)
        return;
    for (u = 0; u < st->nthreads; u++)
    {
        for (i = 0; i < V2_CAP_SLOTS; i++)
        {
            v2_capslot_t *c = &st->caps[u][i];
            if (c->valid && c->obj == f && !c->root)
                c->valid = 0;
        }
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            v2_mapslot_t *m = &st->vm[u][i];
            if (m->valid && m->frame == f)
                m->valid = 0;
        }
    }
}

/* REVOKE t slot: destroy every NON-ROOT cap to the object system-wide,
 * drop every mapping to it. Roots (the allocator's caps) survive so the
 * mem_server can re-issue. Mirrors d_revoke. */
static inline int v2_revoke(v2_caps_t *st, unsigned long t, unsigned long slot)
{
    if (!st || !v2_has_cap(st, t, slot))
        return V2_ERR_INVALID;
    v2_revoke_frame(st, st->caps[t][slot].obj);
    return V2_OK;
}

/* Slot holding a W-cap to frame f in t's table? (mirrors the d_write/d_read
 * existential; witness is found by bounded scan). */
static inline int v2_find_wcap(const v2_caps_t *st, unsigned long t, unsigned long f)
{
    int i;
    if (!v2_cap_holder_ok(st, t))
        return 0;
    for (i = 0; i < V2_CAP_SLOTS; i++)
    {
        const v2_capslot_t *c = &st->caps[t][i];
        if (c->valid && (c->rights & V2_RIGHT_W) && c->obj == f && v2_cap_ok(c->obj, c->rights))
            return 1;
    }
    return 0;
}

static inline int v2_find_rcap(const v2_caps_t *st, unsigned long t, unsigned long f)
{
    int i;
    if (!v2_cap_holder_ok(st, t))
        return 0;
    for (i = 0; i < V2_CAP_SLOTS; i++)
    {
        const v2_capslot_t *c = &st->caps[t][i];
        if (c->valid && (c->rights & V2_RIGHT_R) && c->obj == f && v2_cap_ok(c->obj, c->rights))
            return 1;
    }
    return 0;
}

/* Data path: needs cap right AND mapping right. Mirrors d_write/d_read. */
static inline int v2_write(v2_caps_t *st, unsigned long t, unsigned long vpn, uint64_t val)
{
    int i;
    unsigned long f;
    if (!st)
        return V2_ERR_INVALID;
    i = v2_vm_find(st, t, vpn);
    if (i < 0)
        return V2_ERR_INVALID;
    if (!(st->vm[t][i].rights & V2_RIGHT_W))
        return V2_ERR_INVALID;
    f = st->vm[t][i].frame;
    if (f >= (unsigned long)V2_FRAMES_MAX)
        return V2_ERR_INVALID;
    if (!v2_find_wcap(st, t, f))
        return V2_ERR_INVALID;
    st->fdata[f] = val;
    return V2_OK;
}

static inline int v2_read(v2_caps_t *st, unsigned long t, unsigned long vpn, uint64_t *out)
{
    int i;
    unsigned long f;
    if (!st || !out)
        return V2_ERR_INVALID;
    *out = 0;
    i = v2_vm_find(st, t, vpn);
    if (i < 0)
        return V2_ERR_INVALID;
    if (!(st->vm[t][i].rights & V2_RIGHT_R))
        return V2_ERR_INVALID;
    f = st->vm[t][i].frame;
    if (f >= (unsigned long)V2_FRAMES_MAX)
        return V2_ERR_INVALID;
    if (!v2_find_rcap(st, t, f))
        return V2_ERR_INVALID;
    *out = st->fdata[f];
    return V2_OK;
}

/* W^X over mappings (mirrors noexec_vm): no mapping may carry both W and X.
 * QX is ignored here (never set on mappings: v2_map rejects it). */
static inline int v2_vm_noexec(const v2_caps_t *st)
{
    unsigned long t;
    int i;
    if (!st)
        return 0;
    for (t = 0; t < st->nthreads; t++)
    {
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            if (st->vm[t][i].valid && (st->vm[t][i].rights & V2_RIGHT_W) && (st->vm[t][i].rights & V2_RIGHT_X))
                return 0;
        }
    }
    return 1;
}

/* ELF validation (mirrors elf_ok): magic, 1..4 segments, each 1..512
 * pages, never W+X. */
static inline int v2_elf_ok(int magic_ok, const v2_phdr_t *ph, unsigned long n)
{
    unsigned long i;
    if (!magic_ok)
        return 0;
    if (n < 1 || n > (unsigned long)V2_PHDRS_MAX)
        return 0;
    if (!ph)
        return 0;
    for (i = 0; i < n; i++)
    {
        if (ph[i].len < 1 || ph[i].len > (unsigned long)V2_SEG_LEN_MAX)
            return 0;
        if (ph[i].write && ph[i].exec)
            return 0;
    }
    return 1;
}

/* Pages the loader maps (mirrors elf_map): (vpn, writable) per page. */
static inline unsigned long v2_elf_map_count(const v2_phdr_t *ph, unsigned long n)
{
    unsigned long i, total = 0;
    if (!ph)
        return 0;
    for (i = 0; i < n; i++)
        total += ph[i].len;
    return total;
}

static inline int v2_elf_map(const v2_phdr_t *ph, unsigned long n, unsigned long *out_vpn, int *out_w,
                             unsigned long cap, unsigned long *out_n)
{
    unsigned long i, k, at = 0;
    if (!ph || !out_vpn || !out_w || !out_n)
        return V2_ERR_INVALID;
    *out_n = 0;
    if (v2_elf_map_count(ph, n) > cap)
        return V2_ERR_OVERFLOW;
    for (i = 0; i < n; i++)
    {
        for (k = 0; k < ph[i].len; k++)
        { /* bound: V2_SEG_LEN_MAX */
            out_vpn[at] = ph[i].vpn + k;
            out_w[at] = ph[i].write ? 1 : 0;
            at++;
        }
    }
    *out_n = at;
    return V2_OK;
}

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
