/*
 * vm_pagetable.h - boot page tables, fixed display leaves and device-leaf teardown.
 *
 * Verbatim split from vm.c; included only by vm.c as the single kernel
 * translation unit. Not standalone: shares page-table arrays, capability
 * tables and helpers defined earlier in the TU.
 */
#ifndef VM_PAGETABLE_H
#define VM_PAGETABLE_H

/* Fixed display leaves for tid 10 (S4a/S4d/S4g/S4h): LFB, ECAM/VBE,
 * double-buffer, compositor arena, resize windows. Factored out of
 * pagetable_init so respawn can reinstall them after reclaim strips
 * the catalog windows (supervision reloads the ELF but the fixed
 * leaves are not part of the ELF image). */
void vm_install_fixed_leaves(int tid)
{
    if (tid != 10)
        return;
    l1_t[tid][6] = pte_table(l0_guifb);
    l1_t[tid][7] = pte_table(l0_guiecam);
    /* S4g double buffer (other half of the 800x1200 virtual screen). */
    l1_t[tid][5] = pte_table(l0_guifb2);
    /* S4d compositor arena: three RW, never-X 2 MB U-mode megapages
     * (VA == PA). Fixed display memory, mapped only here, like the
     * LFB/ECAM leaves above. The server composites into the RAM
     * terminal surface and blits the frame to l0_guifb. */
    l1_t[tid][12] = pte_leaf(GUI_SURF_PHYS, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    l1_t[tid][13] = pte_leaf(GUI_SURF_PHYS + 0x200000UL, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    l1_t[tid][14] = pte_leaf(GUI_SURF_PHYS + 0x400000UL, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    /* S4h: two more window segments for resize/maximize. Their PAs
     * are not 2 MB aligned, so each is one page table of U-mode
     * leaves; the VAs are 0x82000000 and 0x82200000 (VPN[1] 16/17). */
    for (int i = 0; i < (int)GUI_WIN_B_PAGES; i++)
        l0_win_b[i] = pte_leaf(GUI_WIN_B_PHYS + (uintptr_t)i * 4096UL,
                               PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    for (int i = 0; i < (int)GUI_WIN_C_PAGES; i++)
        l0_win_c[i] = pte_leaf(GUI_WIN_C_PHYS + (uintptr_t)i * 4096UL,
                               PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    l1_t[tid][16] = pte_table(l0_win_b);
    l1_t[tid][17] = pte_table(l0_win_c);
}

void pagetable_init(void)
{
    extern char _stext[], _erx[];
    uintptr_t text_start = (uintptr_t)_stext & ~0xFFFUL;
    uintptr_t text_end = ((uintptr_t)_erx + 0xFFFUL) & ~0xFFFUL;
    for (int i = 0; i < 512; i++)
    {
        uintptr_t pa = 0x80200000UL + (uintptr_t)i * 4096;
        uint64_t f = PTE_R | PTE_W | PTE_A | PTE_D;
        if (pa >= text_start && pa < text_end)
            f = PTE_R | PTE_X | PTE_A;
        l0_k[i] = pte_leaf(pa, f);
    }
    trap_guard_unmap();
    for (int i = 0; i < 512; i++) /* bound: 512 */
        l0_frames[i] = pte_leaf(V2_FRAME_PHYS_BASE + (uintptr_t)i * 4096, PTE_R | PTE_W | PTE_A | PTE_D);
    l1_m[128] = pte_leaf(0x10000000UL, PTE_R | PTE_W | PTE_A | PTE_D);
    /* Phase-2 NIC: S-only RW leaves for the PLIC region
     * (0x0c000000-0x0c3fffff: priority/pending/enable + hart-0
     * threshold/claim), mirroring the l1_m[128] UART line. */
    l1_m[96] = pte_leaf(0x0c000000UL, PTE_R | PTE_W | PTE_A | PTE_D);
    l1_m[97] = pte_leaf(0x0c200000UL, PTE_R | PTE_W | PTE_A | PTE_D);
    /* S4a GUI ECAM/LFB/VBE S-leaves are GONE (D6): the kernel maps the
     * display windows ONLY into tid 10's U-mode tables below, and the
     * display server (userspace) owns the one config page, BAR assignment
     * and the VBE mode. There is no S-mode ECAM/LFB/VBE alias, so a kernel
     * bug cannot touch PCI config or the framebuffer. */
    /* The virtio transport U-leaves (l0_netmmio/blkmmio/rngmmio/kbdmmio/
     * mousemmio) are NOT filled here: their contents depend on which
     * transport each device was found at, and discovery (device_init) runs
     * after this pre-MMU builder. vm_wire_device_leaves() fills one page per
     * owner and wires them once discovery is known. */
    /* S4a GUI U-leaves: fixed display windows, RW never X (W^X).
     * - LFB: exactly GUI_LFB_PAGES (469) pages covering the 800x600x32
     *   frame at GUI_LFB_PHYS; the display server assigns BAR0 to that base.
     * - ECAM leaf: entry 0 = the display function's one config page
     *   (bus 0, dev 1, fn 0 -> ECAM offset 0x8000), entry 1 = the VBE
     *   register page at GUI_VBE_PHYS (BAR2). The server mask-probes and
     *   assigns both BARs; no other PCI function is reachable. */
    for (int k = 0; k < GUI_LFB_PAGES; k++) /* bound: GUI_LFB_PAGES (469) */
        l0_guifb[k] = pte_leaf(GUI_LFB_PHYS + (unsigned long)k * 4096UL, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    /* S4g: the back frame's window, page granular from the page-aligned start
     * of the second frame (VRAM + 1,920,000 is not 2 MB aligned). */
    for (int k = 0; k < (int)GUI_LFB2_PAGES; k++) /* bound: GUI_LFB2_PAGES (~470) */
        l0_guifb2[k] = pte_leaf(GUI_FB2_PHYS + (unsigned long)k * 4096UL, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    l0_guiecam[0] =
        pte_leaf(GUI_ECAM_PHYS + GUI_ECAM_DEVFN_OFFSET, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    l0_guiecam[1] = pte_leaf(GUI_VBE_PHYS, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    /* Per-thread VSpaces: shared kernel/leaf/frame/UART regions are wired
     * through each thread's own l1_t; the per-thread frame window
     * (l0_u_t) stays zero until Task 3 maps frames. The old .udata megapage
     * (l1_t[t][3]) is GONE: R1.1 forbids any shared writable region, and
     * after Task 1.1 .udata holds no thread-reachable data. */
    for (int t = 0; t < NTHREADS; t++)
    { /* bound: NTHREADS */
        l1_t[t][1] = pte_table(l0_k);
        l1_t[t][2] = pte_leaf(0x80400000UL, PTE_R | PTE_X | PTE_U | PTE_A);
        l1_t[t][4] = pte_table(l0_u_t[t]);
        /* Private stack (R1.1): map ONLY tid t's own registered pages into
         * its l0_stack table; every other entry stays invalid, so another
         * thread's stack VA has no leaf here and any access faults. */
        {
            unsigned long lo = vm_ustack_lo(t);
            unsigned long hi = vm_ustack_hi(t);
            for (unsigned long pa = lo; pa < hi; pa += 4096UL)
            { /* bound: V2_STACK_MAX_PAGES (512) */
                l0_stack[t][(pa - UBASE_STACK) >> 12] = pte_leaf(pa, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
            }
        }
        l1_t[t][8] = pte_table(l0_stack[t]);
        l1_t[t][11] = pte_table(l0_frames);
        /* S4a/S4d GUI display leaves (fixed, not virtio): LFB + config/VBE
         * exist ONLY in tid 10's tables (GUI_LFB_UVA 0x80C00000 = VPN[1] 6,
         * GUI_ECAM_UVA 0x80E00000 = VPN[1] 7). The virtio transport leaves
         * (VPN[1] 5/6/9/10 for net/blk/rng/kbd/mouse) are wired later by
         * vm_wire_device_leaves() from the DISCOVERED transport indices, so
         * pagetable_init (pre-MMU, pre-discovery) cannot wire them. */
        vm_install_fixed_leaves(t);
        root_pt_t[t][0] = pte_table(l1_m);
        root_pt_t[t][2] = pte_table(l1_t[t]);
    }
    /* R1.1 anti-vacuity: the QEMU cross-thread probe (kernel/user.c
     * test_cap_thread, tid 7) reads
     * UBASE_STACK, so that VA MUST be tid 0's stack base (the linker script
     * anchors ustack_a first at UBASE_STACK). The gate asserts this marker,
     * so a layout reorder fails the gate instead of silently turning the
     * probe into a read of unmapped-everywhere memory (a vacuous pass). */
    if (vm_ustack_lo(0) == UBASE_STACK)
        kputs("XREAD: tid=0 stack base ok\n");
    else
        kputs("XREAD: tid=0 stack base BAD\n");
}

/* ---- R1.2 per-device MMIO leaves ----
 * Wired by vm_wire_device_leaves() in kernel/dev_wire.c, called from kboot
 * after device_init() discovers the transports and before the first thread
 * is entered. pagetable_init() runs pre-MMU and pre-discovery, so it cannot
 * wire the virtio transport leaves (their contents depend on the discovered
 * indices); it wires only the fixed LFB/ECAM display leaves above. */

/* ---- R1.3 device-leaf teardown ----
 * vm_clear_device_leaves(t) removes tid t's device-leaf wiring: it zeroes
 * exactly the l1 entries the catalog says t owns (dev_leaf_owned_windows(),
 * the one home for the set - never a hardcoded index list) and fences, so a
 * reused slot inherits no device window. QDESTROY calls it for each dying tid;
 * the Task 1.6 fatal-fault path will call it too. */
void vm_clear_device_leaves(int tid)
{
    unsigned char vpns[DEV_LEAVES_MAX];
    int n;
    int i;
    if (tid < 0 || tid >= NTHREADS)
        return;
    n = dev_leaf_owned_windows(tid, vpns, DEV_LEAVES_MAX);
    for (i = 0; i < n; i++)
    { /* bound: DEV_LEAVES_MAX (vpn1 is < 256, inside the 512-entry l1) */
        l1_t[tid][vpns[i]] = 0;
    }
    v2_sfence_all();
}

#endif /* VM_PAGETABLE_H */
