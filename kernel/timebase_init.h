/*
 * timebase_init.h - tick, RAM floor and platform base initialization.
 *
 * Verbatim split from timebase.c; included only by timebase.c in
 * the kernel single-TU build. Not standalone: shares tick and
 * DTB scan state defined in earlier unity headers.
 */
#ifndef TIMEBASE_INIT_H
#define TIMEBASE_INIT_H

void v2_timebase_init_from_dtb(const void *dtb)
{
    fdt_scan(dtb);
    if (scan_hz != 0)
        tick_hz = scan_hz;
    kputs("TIMEBASE: ");
    kputdec((unsigned long)tick_hz);
    kputs(" Hz\n");
    /* RAM floor: the fixed map touches up to V2_RAM_TOP_FLOOR; booting
     * on less RAM faults obscurely deep in paging setup. Fail loud
     * and early instead. Unknown /memory (0) keeps the QEMU-virt
     * assumption (the only supported platform today). */
    if (scan_mem_top != 0 && scan_mem_top < (uint64_t)V2_RAM_TOP_FLOOR)
    {
        kputs("RAMFLOOR: FAIL top=");
        kputhex(scan_mem_top);
        kputs(" need>=");
        kputhex((uint64_t)V2_RAM_TOP_FLOOR);
        kputs("\nRAMFLOOR: parking (insufficient RAM)\n");
        for (;;)
            asm volatile("wfi");
    }
    if (scan_mem_top != 0)
    {
        kputs("RAMFLOOR: ok top=");
        kputhex(scan_mem_top);
        kputs("\n");
    }
    /* Platform bases: DTB values are authoritative when found (must be
     * page-aligned); missing nodes keep the QEMU-virt defaults with a
     * partial warning. The kernel pokes PLIC/UART/virtio only through
     * the v2_*_base_v globals from here on. */
    {
        struct {
            const char *name;
            uint64_t found;
            unsigned long *slot;
        } checks[3] = {{"plic", scan_plic_base, &v2_plic_base_v},
                       {"uart", scan_uart_base, &v2_uart_base_v},
                       {"virtio_mmio", scan_virtio_base, &v2_virtio_base_v}};
        unsigned long i;
        int partial = 0;
        for (i = 0; i < 3u; i++) /* bound: checks table */
        {
            if (checks[i].found != 0)
            {
                if ((checks[i].found & 0xFFFULL) != 0)
                {
                    kputs("PLATFORM: BAD ");
                    kputs(checks[i].name);
                    kputs(" dtb=");
                    kputhex(checks[i].found);
                    kputs("\nPLATFORM: parking (unaligned base)\n");
                    for (;;)
                        asm volatile("wfi");
                }
                *checks[i].slot = (unsigned long)checks[i].found;
            }
            else
                partial = 1;
        }
        if (partial)
        {
            kputs("PLATFORM: partial plic=");
            kputhex(scan_plic_base);
            kputs(" uart=");
            kputhex(scan_uart_base);
            kputs(" virtio=");
            kputhex(scan_virtio_base);
            kputs(" (assuming QEMU virt)\n");
        }
        else
            kputs("PLATFORM: ok\n");
        /* RTC is optional (REALTIME clock only): install a found,
         * page-aligned base; absent keeps v2_rtc_base_v == 0 and the
         * Linux personality refuses REALTIME with -ENOSYS. */
        if (scan_rtc_base != 0 && (scan_rtc_base & 0xFFFULL) == 0)
            v2_rtc_base_v = (unsigned long)scan_rtc_base;
        if (scan_harts > 1u)
        {
            kputs("PLATFORM: warn harts=");
            kputdec(scan_harts);
            kputs(" (all schedule under BKL)\n");
        }
    }
}

#endif /* TIMEBASE_INIT_H */
