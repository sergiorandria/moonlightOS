/* kboot.c - boot orchestrator (SRP: boot sequence only).
 *
 * Split down over SOLID Sprint 1/1b (production-ready): console.c owns
 * the SBI/console, vm.c the address spaces + frame pool, device.c the
 * discovery, sched.c the threads, syscall*.c the trap plane, elf_loader.c
 * the spawns. kboot() only coordinates module init + thread setup. */
#include <stdint.h>

#include "caps.h"
#include "dev_leaves.h"
#include "initrd.h"
#include "ipc.h"
#include "ipc_deadlock.h"
#include "irq.h"
#include "kinternal.h"
#include "qube.h"
#include "services.h" /* service/qube catalog + V2_BOOT_ISOLATED placement */
#include "stack_layout.h"
#include "uentry.h"

/* R1.9/S10: grant one QX capability (the qube-cross IPC gate bit) to `tid`.
 * The IPC raw gate (qube_raw_ok) denies a cross-qube delivery unless the
 * SENDER holds QX, so a service placed in a non-zero qube needs QX both to
 * reach its peer and to be reached by it. QX is an IPC gate bit only, never a
 * memory right (caps.h): the cap names no frame (V2_QX_OBJ) and carries no
 * R/W/X. Fails silently (no free slot) rather than corrupting a frame cap. */
static void qube_grant_qx(int tid)
{
    int s;
    if (tid < 0 || tid >= NTHREADS)
        return;
    for (s = 0; s < V2_CAP_SLOTS; s++)
    { /* bound: V2_CAP_SLOTS */
        if (!caps.caps[tid][s].valid)
        {
            caps.caps[tid][s].valid = 1;
            caps.caps[tid][s].obj = V2_QX_OBJ;
            caps.caps[tid][s].rights = V2_RIGHT_QX;
            caps.caps[tid][s].root = 0;
            return;
        }
    }
}

void kboot(uint64_t hartid, const void *dtb)
{
    (void)hartid; /* _start parked every hart != 0; OpenSBI gives us hart 0. */
    /* Parse the timebase before anything arms the timer or derives a
     * deadline from rdtime (timebase.c; DTB readable pre-MMU, VA == PA). */
    v2_timebase_init_from_dtb(dtb);
    kputs("TIMEBASE: ");
    kputdec((unsigned long)v2_tick_hz());
    kputs(" Hz\n");
    irq_init();
    if (v2_dev_leaves_mapped_count() <= 0)
        kputs("DEVLEAF: none live\n");
    kputs("v2 stage2: S-mode entry (OpenSBI)\n");
    for (int e = 0; e < V2_NEP; e++) /* bound: V2_NEP (11) */
        v2_ep_init(&eps[e]);
    ipc_deadlock_init();
    frame_pool_init();
    qube_init(qube_of, (unsigned long)NTHREADS); /* all threads start in qube 0 */
    initrd_init();
    v2_caps_init(&caps, NTHREADS);
    kputs("[caps] init: thread 0 has root caps to all frames\n");
    /* Register each tid's private window (R1.1), pre-MMU. Fail closed: the
     * model rejects an overlapping / out-of-region registration, and a
     * rejected one prints a BAD marker the gate pins ABSENT — so a bad
     * authored layout can never boot with a silent (vacuous) pass. The
     * marker literal lives here, not in user.c (which must emit no .rodata). */
    if (user_stacks_init() != 0)
        kputs("XREAD: ustack layout BAD\n");
    else
        kputs("XREAD: ustack layout ok\n");
    /* Per-tid private stacks (R1.1): the top comes from the registered model,
     * never a hand-maintained table that can drift from kernel/user.c. */
    for (int t = 0; t < NTHREADS; t++)
    { /* bound: NTHREADS */
        u_sp[t] = (uint64_t)vm_ustack_top(t);
    }
    pagetable_init();
    uintptr_t root = (uintptr_t)root_pt_t[0];
    uint64_t satp = (8UL << 60) | ((root >> 12) & 0xFFFFFFFFFFFUL);
    asm volatile("csrw satp, %0" ::"r"(satp) : "memory");
    asm volatile("sfence.vma" ::: "memory");
    asm volatile("csrc sstatus, %0" ::"r"((1UL << 18) | (1UL << 19)) : "memory");
    kputs("MoonlightOS v2 kernel\n");
    kputs("v2: satp Sv39 on, U-bit split (k U=0 / u U=1), SUM=0\n");
    device_init();
    /* R1.2: discovery is known now, so fold each device owner's ONE
     * discovered transport page into its window. Runs after device_init and
     * before the first thread is entered (nothing reaches a device window in
     * between - no thread runs until the enter_thread at the end of kboot);
     * the wiring fences internally. */
    vm_wire_device_leaves();

    for (int i = 0; i < NTHREADS; i++)
    { /* bound: NTHREADS */
        for (int r = 0; r < 32; r++)
            threads[i].regs[r] = 0;
        threads[i].sepc = 0;
        /* App compartments start DEAD, not parked: SPAWN claims a slot by
         * state (T_DEAD) alone, so a parked slot would make every desktop
         * launch fail with V2_ERR_OVERFLOW while the table still looks
         * half empty. A dead slot has no sepc, which is correct - the app
         * ELF load sets both the entry and the stack pointer. */
        threads[i].state = (i >= T_APP_FIRST) ? T_DEAD : T_PARKED;
        threads[i].ipc_ptr = 0;
        threads[i].ipc_cap = 0;
        threads[i].notify = 0;
        threads[i].wait_kind = V2_WK_NONE;
        threads[i].vspace_root_ppn = (8UL << 60) | (((uintptr_t)root_pt_t[i] >> 12) & 0xFFFFFFFFFFFUL);
    }
    /* A valid trap target must exist BEFORE interrupts are enabled: a stale
     * firmware timer can pend and fire at SIE-enable, while cur_ctx is still
     * NULL -> entry faults loading ctx -> fault loop. Parked + mapped is
     * always safe (handler prints and halts). */
    cur = 0;
    cur_ctx = &threads[0];
    trap_stack_top = (uintptr_t)(trap_stack + sizeof(trap_stack));
    asm volatile("csrw sscratch, %0" ::"r"(trap_stack_top) : "memory");
    /* Arm our timer BEFORE enabling: reprograms stimecmp, de-asserting any
     * stale firmware pending bit. */
    sbi_set_timer(rdtime() + v2_tick_delta());
    /* Phase-2 NIC PLIC setup lives in the discovery block above (priority
     * + enable for the found IRQ, threshold 0 on the claimed context). */
    asm volatile("csrs sie, %0" ::"r"((1UL << 5) | (1UL << 9)) : "memory"); /* STIE + SEIE */
    asm volatile("csrs sstatus, %0" ::"r"(1UL << 1) : "memory");            /* SIE */

    /* Thread 0: compositor client demo. It sends WM calls to the display
     * server and blocks on the reply, so it cannot spin; it stays parked
     * only after its demo completes. */
    threads[0].regs[2] = u_sp[0];
    threads[0].sepc = (uint64_t)user_a_main;
    threads[0].state = T_RUNNABLE;
    threads[1].regs[2] = u_sp[1];
    threads[1].sepc = (uint64_t)user_b_main;
    threads[1].state = T_RUNNABLE;
    threads[2].regs[2] = u_sp[2];
    threads[2].sepc = (uint64_t)mem_server_main;
    threads[2].state = T_RUNNABLE;
    /* Thread 7 is the scratch slot: it keeps the in-kernel capability demo
     * (CAP/OK/DU/NP markers) that thread 3 ran before the S2 brokers took
     * threads 3-4 (and the S3 packet plane takes threads 5-6). */
    threads[7].regs[2] = u_sp[7];
    threads[7].sepc = (uint64_t)test_cap_thread;
    threads[7].state = T_RUNNABLE;
    /* Capture every spawn result: the services-up marker below is printed
     * ONLY if all seven succeed. The return values used to be discarded, so
     * "Services: ... up" claimed success even when a spawn had failed. */
    int sp_mem = elf_loader_spawn("mem_server", 0, 2, "FAIL; stub");
    int sp_shell = elf_loader_spawn("shell", 1, 1, "FAIL; parked");
    int sp_console = elf_loader_spawn("console", 3, 3, "FAIL; parked");
    int sp_tty = elf_loader_spawn("tty", 4, 4, "FAIL; parked");
    int sp_vault = elf_loader_spawn("vault", 8, 8, "FAIL or missing; parked");
    int sp_cryptblk = elf_loader_spawn("cryptblk", 9, 9, "FAIL or missing; parked");
    int sp_gui = elf_loader_spawn("gui", 10, 10, "FAIL; parked");
    /* Network compartment: owns the virtio-net transport (R1.2 leaf) and both
     * DMA queues through the kernel window; the shell reaches it over ep 6.
     * Same qube 0 as the other non-quarantined services, so the IPC gate needs
     * no QX grant. */
    int sp_net = elf_loader_spawn("net", 6, 6, "FAIL; parked");
    int services_up = sp_mem && sp_shell && sp_console && sp_tty && sp_vault && sp_cryptblk && sp_gui && sp_net;

    /* Qube assignments (R1.9 / S10): the vault<->cryptblk seed handoff checks
     * the peer's qube (cryptblk requires the reply's sqb == 6; vault's RANDOM
     * arm requires the request's req_qb == 7), so those two services sit in the
     * qubes their own protocol requires. Every other service stays in qube 0.
     * The placement itself lives in kernel/services.h (V2_BOOT_ISOLATED): one
     * list feeds this loop and the topology test that cross-checks the qrexec
     * broker, so the two cannot drift. qube_next stays 1: boot consumes no
     * QCREATE label. */
#define V2_PLACE_QUBE(tid, q) qube_of[tid] = (q);
    V2_BOOT_ISOLATED(V2_PLACE_QUBE)
#undef V2_PLACE_QUBE
    qube_next = 1;   /* Next available qube for future isolation */
    /* QX grants (see qube_grant_qx): the IPC raw gate denies a cross-qube
     * delivery unless the sender holds QX, so the prober and both ends of the
     * vault<->cryptblk rendezvous are granted QX at boot. */
    qube_grant_qx(1);
    qube_grant_qx(8);
    qube_grant_qx(9);

    /* Honest boot marker: the gate asserts this exact whole line. If any
     * spawn above failed, print a clearly-not-passing alternative so the
     * assertion fails instead of matching an unconditional success claim. */
    if (services_up)
        kputs("Services: mem+console+tty+vault+cryptblk+gui+net up\n");
    else
        kputs("Services: INCOMPLETE\n");

    /* Disable verbose runtime logging now that boot is complete */
    boot_log_enabled = 0;

    /* Microbenchmarks (no-op unless built with BENCH=1). Runs after every
     * service is spawned and labelled, so the probes see the real cap tables
     * and the real frame occupancy instead of an empty boot state. */
    kbench();

    /* Boot complete - enter scheduler at thread 2 (mem_server) */
    kputs("v2: entering U-mode\n");
    enter_thread(2);
}
