/* elf_loader.c - initrd -> thread VSpace spawning (SRP: ELF lifecycle).
 *
 * Factor of the repeated spawn blocks from kboot() (SOLID Sprint 1).
 * v2_elf_load still lives in elf.c; this module only orchestrates the
 * lookup + load + PTE sync + state transition. */
#include <stdint.h>

#include "caps.h"
#include "elf.h"
#include "initrd.h"
#include "kinternal.h"
#include "supervise.h"

/* Respawn registry (supervise.h): boot spawns of eligible tids record
 * their image here; elf_loader_respawn() re-runs the spawn within budget
 * after a fatal fault or deliberate exit. */
typedef struct
{
    const char *name;
    const char *fail;
    unsigned index;
    v2_respawn_state_t state;
} v2_respawn_entry_t;

static v2_respawn_entry_t respawn_tab[NTHREADS];

static int elf_spawn_impl(const char *name, unsigned index, unsigned tid, const char *fail)
{
    /* Footgun guard: callers must name a real slot (all current callers
     * pass literals, and INVOKE SPAWN/FORK allocate internally, but a
     * future caller with a dynamic tid would OOB-write threads[]/u_sp[]
     * silently). Fail closed like every other validation here. */
    if (tid >= (unsigned)NTHREADS)
        return 0;
    const uint8_t *elf_data;
    uint32_t elf_size;
    uint64_t entry = 0, brk = 0;
    if (initrd_lookup(index, &elf_data, &elf_size) == 0 &&
        v2_elf_load(elf_data, (size_t)elf_size, &caps, tid, &entry, &brk) == V2_OK && entry != 0)
    {
        v2_pte_sync(tid);
        threads[tid].regs[2] = u_sp[tid];
        threads[tid].sepc = entry;
        threads[tid].running_hart = -1; /* not running until enter_thread */
        threads[tid].state = T_RUNNABLE;
        kputs("[spawn] ");
        kputs(name);
        kputs(" ELF ok\n");
        return 1;
    }
    kputs("[spawn] ");
    kputs(name);
    kputs(" ELF ");
    kputs(fail);
    kputs("\n");
    return 0;
}

/* elf_loader_spawn: load initrd index into thread tid's VSpace.
 * On success: PTEs synced, stack reset, sepc=entry, thread runnable.
 * On failure: prints the caller-supplied fail suffix, thread keeps its
 * stub entry. Returns 1 on success, 0 on failure. Supervised tids
 * (supervise.h) are registered for respawn with a fresh budget. */
int elf_loader_spawn(const char *name, unsigned index, unsigned tid, const char *fail)
{
    if (tid < (unsigned)NTHREADS && v2_respawn_register(&respawn_tab[tid].state, tid))
    {
        respawn_tab[tid].name = name;
        respawn_tab[tid].fail = fail;
        respawn_tab[tid].index = index;
    }
    return elf_spawn_impl(name, index, tid, fail);
}

/* Respawn a dead supervised service from its boot image. The caller must
 * have reclaimed the slot first (fault path and park-exit path do).
 * Consumes one budget unit per attempt, success or not, so a
 * deterministically crashing image stops being retried. Returns 1 when
 * the thread is runnable again. */
int elf_loader_respawn(unsigned tid)
{
    v2_respawn_entry_t *e;
    if (tid >= (unsigned)NTHREADS)
        return 0;
    e = &respawn_tab[tid];
    if (!e->state.registered)
        return 0;
    if (!v2_respawn_consume(&e->state, tid))
    {
        kputs("[supervise] tid=");
        kputdec((unsigned long)tid);
        kputs(" respawn budget exhausted; stays dead\n");
        return 0;
    }
    kputs("[supervise] tid=");
    kputdec((unsigned long)tid);
    kputs(" respawn: ");
    kputs(e->name);
    kputs("\n");
    if (!elf_spawn_impl(e->name, e->index, tid, e->fail))
        return 0;
    /* Reclaim stripped the device leaves (R1.3 teardown); reinstall
     * them or the fresh instance faults on its first MMIO access
     * (gui ECAM probe looped respawn forever). Wiring is idempotent. */
    vm_wire_device_leaves();
    vm_install_fixed_leaves((int)tid);
    v2_sfence_all();
    return 1;
}

/* Park-exit hook (syscall_ipc.c): a supervised service that exits on
 * purpose (park a0=1) reclaims its slot and respawns within budget.
 * The plain park-exit path normally leaves frames for a reusing SPAWN;
 * a respawn reuses the slot immediately, hence the reclaim here.
 * Ineligible tids are a no-op (their frames stay for SPAWN reuse). */
void elf_loader_on_clean_exit(unsigned tid)
{
    if (!v2_respawn_eligible(tid))
        return;
    (void)v2_tid_reclaim((unsigned long)tid);
    (void)elf_loader_respawn(tid);
}
