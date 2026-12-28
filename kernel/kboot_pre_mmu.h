/*
 * kboot_pre_mmu.h - timebase, IRQ, endpoint, pool, initrd, caps and stack layout initialization.
 *
 * Verbatim split from kboot.c; included only inside kboot in kboot.c.
 */
#ifndef KBOOT_PRE_MMU_H
#define KBOOT_PRE_MMU_H

    (void)hartid; /* _start parked every hart != 0; OpenSBI gives us hart 0. */
    /* Timebase before the timer arms (timebase.c prints TIMEBASE). */
    v2_timebase_init_from_dtb(dtb);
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

#endif /* KBOOT_PRE_MMU_H */
