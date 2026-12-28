/*
 * kboot_paging.h - per-thread stacks, page tables, satp, device discovery and leaf wiring.
 *
 * Verbatim split from kboot.c; included only inside kboot in kboot.c.
 */
#ifndef KBOOT_PAGING_H
#define KBOOT_PAGING_H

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

#endif /* KBOOT_PAGING_H */
