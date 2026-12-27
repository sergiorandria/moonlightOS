/*
 * vm_state.h - Sv39 layout assertions, page-table state and PTE builders.
 *
 * Verbatim split from vm.c; included only by vm.c as the single kernel
 * translation unit. Not standalone: shares page-table arrays, capability
 * tables and helpers defined earlier in the TU.
 */
#ifndef VM_STATE_H
#define VM_STATE_H

/* ---- Sv39 ---- */

/* Pool window (Task 4): 32x4K = 128K, trivially inside both the l0_frames
 * identity map (512 pages = 2M) and the free region above the image. */
_Static_assert((unsigned long)V2_FRAMES_MAX * 4096UL <= 512UL * 4096UL,
               "frame pool must fit the l0_frames identity map");
/* S4d: the compositor arena sits above the frame pool and is 2 MB aligned,
 * so the l1 megapage leaves below are legal and cannot alias a frame. */
_Static_assert(GUI_SURF_PHYS % (2UL * 1024UL * 1024UL) == 0,
               "GUI surface must be 2MB aligned for megapage leaves");
_Static_assert(GUI_SURF_PHYS >= V2_FRAME_PHYS_BASE + (unsigned long)V2_FRAMES_MAX * 4096UL,
               "GUI surface must not overlap the frame pool");
_Static_assert(GUI_TERM_VA + GUI_FB_SIZE <= GUI_WIN_VA,
               "terminal surface must not overlap the window arena");
_Static_assert(GUI_WIN_VA + 0x420000UL <=
                   GUI_SURF_PHYS + (unsigned long)GUI_SURF_PAGES * 4096UL,
               "window segment 0 must stay inside the mapped arena");
/* S4h: extra window segments use free RAM outside the pool; page aligned
 * but not 2 MB aligned, so page tables, not megapage leaves. */
_Static_assert(GUI_WIN_B_PHYS % 4096UL == 0 &&
                   GUI_WIN_B_PHYS >= V2_FRAME_PHYS_BASE + (unsigned long)V2_FRAMES_MAX * 4096UL &&
                   GUI_WIN_B_PHYS + (unsigned long)GUI_WIN_B_PAGES * 4096UL <= GUI_SURF_PHYS,
               "window segment 1 must sit between the frame pool and the desktop surface");
_Static_assert(GUI_WIN_C_PHYS % 4096UL == 0 &&
                   GUI_WIN_C_PHYS >= 0x81E00000UL + 4096UL &&
                   GUI_WIN_C_PHYS + (unsigned long)GUI_WIN_C_PAGES * 4096UL <= 0x82000000UL,
               "window segment 2 must sit above the RTC page and below 32 MB");
_Static_assert(GUI_WIN_B_PAGES <= 512 && GUI_WIN_C_PAGES <= 512,
               "a leaf page table holds 512 pages");
_Static_assert(GUI_WIN_B_VA % 0x200000UL == 0 && GUI_WIN_C_VA % 0x200000UL == 0,
               "window segment VAs must start on an l1 boundary");
_Static_assert(GUI_WIN_B_VA + (unsigned long)GUI_WIN_B_PAGES * 4096UL <= GUI_WIN_C_VA,
               "window segments 1 and 2 must not share an l1 leaf");
_Static_assert(GUI_WIN_C_VA + (unsigned long)GUI_WIN_C_PAGES * 4096UL <= GUI_WIN_C_VA + 0x200000UL,
               "window segment 2 must fit its l1 leaf");
/* Threads: 0 A, 1 B, 2 mem_server, 3 console, 4 tty, 5-6 net/reserved,
 * 7 CAP stub, 8 vault, 9 cryptblk, 10 gui, 11..19 app compartments.
 * NTHREADS == V2_CAP_THREADS, so growth needs table re-analysis + replay. */
_Static_assert(NTHREADS <= V2_CAP_THREADS, "NTHREADS must fit the caps model + page tables");

/* Per-thread Sv39 VSpaces: root_pt_t[root], l1_t, l0_u_t (frame window),
 * l0_stack (index 8: ONLY tid t's own stack pages, R1.1). l1_m/l0_k/
 * l0_frames are shared and referenced by every thread's tables. */
uint64_t root_pt_t[V2_CAP_THREADS][512] __attribute__((aligned(4096)));
uint64_t l1_t[V2_CAP_THREADS][512] __attribute__((aligned(4096)));
uint64_t l0_u_t[V2_CAP_THREADS][512] __attribute__((aligned(4096)));

/* Mapping generation (SMP 3b lazy + 3c IPI): bumped on every PTE
 * install/clear and every v2_sfence_all batch end. Each hart flushes
 * on its next trap/enter if the gen moved; v2_sfence_all also fires
 * a software IPI so U-mode peers on other harts flush promptly.
 * Fire-and-forget (no ack wait: a peer spinning for the BKL this
 * hart holds could never ack); the gen check bounds staleness. */
unsigned long v2_tlb_gen;
uint64_t l0_stack[V2_CAP_THREADS][512] __attribute__((aligned(4096)));
uint64_t l1_m[512] __attribute__((aligned(4096)));
uint64_t l0_k[512] __attribute__((aligned(4096)));
uint64_t l0_frames[512] __attribute__((aligned(4096)));
/* S4h extra window segments (tid 10 only): page tables because their PAs
 * are not 2 MB aligned. Filled in pagetable_init with U-mode leaves. */
uint64_t l0_win_b[512] __attribute__((aligned(4096)));
uint64_t l0_win_c[512] __attribute__((aligned(4096)));
uint64_t pte_leaf(uint64_t paddr, uint64_t flags)
{
    return ((paddr >> 12) << 10) | flags | PTE_V;
}

/* K9: drop the trap-stack guard leaf so an S-mode overflow faults
 * instead of corrupting the next .bss object. Pre-MMU, before satp. */
static void trap_guard_unmap(void)
{
    extern char _kbase[], _trap_guard[];
    uintptr_t guard = (uintptr_t)_trap_guard;
    uintptr_t kbase = (uintptr_t)_kbase;
    if ((guard & 0xFFFUL) == 0 && guard >= kbase &&
        (guard - kbase) < (uintptr_t)(512 * 4096))
    {
        l0_k[(guard - kbase) >> 12] = 0;
        kputs("K9: trap guard unmapped\n");
    }
    else
        kputs("K9: trap guard layout BAD\n");
}

uint64_t pte_table(uint64_t *tab)
{
    return (((uint64_t)tab >> 12) << 10) | PTE_V;
}


#endif /* VM_STATE_H */
