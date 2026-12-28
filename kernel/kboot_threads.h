/*
 * kboot_threads.h - thread table reset, trap target, timer and interrupt enablement.
 *
 * Verbatim split from kboot.c; included only inside kboot in kboot.c.
 */
#ifndef KBOOT_THREADS_H
#define KBOOT_THREADS_H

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
        threads[i].state = (i >= T_APP_FIRST || i == 7) ? T_DEAD : T_PARKED; /* tid 7: reserved on-demand spawn slot */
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
    trap_stack_top = (uintptr_t)v2_hart_trap_top(0);
    *(hart_state_t **)(trap_stack_top + 16u) = &hart_states[0]; /* trap-entry preset */
#ifdef __CHERI_PURE_CAPABILITY__
    asm volatile("csrw sscratch, %0" ::"r"(__builtin_cheri_address_get((__capability void *)(uintptr_t)trap_stack_top)) : "memory");
#else
    asm volatile("csrw sscratch, %0" ::"r"(trap_stack_top) : "memory");
#endif
    /* Arm timer BEFORE enabling: de-asserts stale firmware pending bit. */
    sbi_set_timer(rdtime() + v2_tick_delta());
    /* Phase-2 NIC PLIC setup lives in the discovery block above (priority
     * + enable for the found IRQ, threshold 0 on the claimed context). */
    asm volatile("csrs sie, %0" ::"r"(SIE_MASK_SSIE | SIE_MASK_STIE | SIE_MASK_SEIE) : "memory"); /* SSIE+STIE+SEIE */
    asm volatile("csrs sstatus, %0" ::"r"(1UL << 1) : "memory");            /* SIE */

#endif /* KBOOT_THREADS_H */
