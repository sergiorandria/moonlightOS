/*
 * dev_wire_platform.h - UART and RTC fixed leaves and owner table wiring.
 *
 * Verbatim split from dev_wire.c; included only inside vm_wire_device_leaves in dev_wire.c.
 */
#ifndef DEV_WIRE_PLATFORM_H
#define DEV_WIRE_PLATFORM_H

    /* UART0 serial-input window for the GUI thread: l1_t[10][3] = UVA
     * 0x80600000. This is a fixed platform page, not a virtio transport, so
     * it uses the non-virtio slot policy and is deliberately NOT recorded in
     * v2_dev_leaf_pa (that table names DMA-window transports). RW: the driver
     * writes IER and reads IIR/LSR/RBR. */
    {
        unsigned long upa = dev_leaf_fill_pa(l0_uartmmio, v2_uart_base_v);
        if (upa != 0)
            l0_uartmmio[0] = pte_leaf((uint64_t)upa, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    }
    /* Goldfish RTC page for the display server's tray clock: l1_t[10][15] =
     * UVA 0x81E00000. READ-ONLY (R|U, no W): the clock is an observation, so
     * a store - an alarm write or a stray pointer - faults to the kernel
     * instead of moving the machine's time. A platform page like UART0, not a
     * virtio transport, so it stays out of v2_dev_leaf_pa. */
    {
        unsigned long rpa = dev_leaf_fill_pa(l0_rtcmmio, (unsigned long)RTC_MMIO_PHYS);
        if (rpa != 0)
            l0_rtcmmio[0] = pte_leaf((uint64_t)rpa, PTE_R | PTE_U | PTE_A);
    }
    /* Wire each leaf into its owner's tables (VPN[1] 5 net/rng, 6 blk,
     * 3 UART, 9 kbd, 10 mouse; each index is otherwise unused in that thread). */
    l1_t[T_NET][5] = pte_table(l0_netmmio);
    l1_t[T_CRYPTBLK][6] = pte_table(l0_blkmmio);
    l1_t[T_VAULT][5] = pte_table(l0_rngmmio);
    l1_t[T_GUI][3] = pte_table(l0_uartmmio);
    l1_t[T_GUI][9] = pte_table(l0_kbdmmio);
    l1_t[T_GUI][10] = pte_table(l0_mousemmio);
    l1_t[T_GUI][15] = pte_table(l0_rtcmmio); /* tray clock (read-only) */
    v2_sfence_all();

#endif /* DEV_WIRE_PLATFORM_H */
