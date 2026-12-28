/*
 * timebase_scan.h - DTB scan results, cell reads and node kinds.
 *
 * Verbatim split from timebase.c; included only by timebase.c in
 * the kernel single-TU build. Not standalone: shares tick and
 * DTB scan state defined in earlier unity headers.
 */
#ifndef TIMEBASE_SCAN_H
#define TIMEBASE_SCAN_H

/* Walk the whole structure block collecting: timebase-frequency (first
 * wins), root #address-cells/#size-cells, the top of the first /memory
 * reg entry, and the reg bases of the plic/uart/virtio_mmio nodes plus
 * the /cpus hart count. Every offset is checked against the block end
 * before use; the offset strictly increases each iteration, so the
 * walk terminates. Results land in scan_* (0 = not found). */
static uint64_t scan_hz;
static uint64_t scan_mem_top;
static uint64_t scan_plic_base;
static uint64_t scan_uart_base;
static uint64_t scan_virtio_base; /* minimum virtio-mmio reg base seen */
static uint64_t scan_rtc_base;    /* first rtc reg base seen */
static unsigned long scan_harts;

static uint64_t fdt_cells(const uint8_t *p, unsigned long cells)
{
    uint64_t v = 0;
    unsigned long i;
    for (i = 0; i < cells; i++) /* bound: cells validated 1..4 */
        v = (v << 32) | (uint64_t)fdt_be32(p + i * 4);
    return v;
}

/* Node kinds by name prefix (unit-address suffix optional). */
enum
{
    FP_OTHER = 0,
    FP_MEMORY,
    FP_PLIC,
    FP_UART,
    FP_VIRTIO,
    FP_CPUS,
    FP_RTC
};

static int fp_node_kind(const uint8_t *nm, unsigned long nlen)
{
    /* prefix match at @ or end-of-name */
    struct {
        const char *s;
        int kind;
    } tab[7] = {{"memory", FP_MEMORY}, {"plic", FP_PLIC}, {"uart", FP_UART},
                {"serial", FP_UART}, {"virtio_mmio", FP_VIRTIO}, {"cpus", FP_CPUS},
                {"rtc", FP_RTC}};
    unsigned long i;
    /* QEMU virt names the PLIC node interrupt-controller@c000000 (the
     * per-cpu intc child is plain "interrupt-controller" without @). */
    if (nlen > 20UL && nm[20] == '@' && name_eq(nm, 20u, "interrupt-controller"))
        return FP_PLIC;
    for (i = 0; i < 7u; i++) /* bound: table size */
    {
        const char *w = tab[i].s;
        unsigned long j = 0;
        int ok = 1;
        while (w[j] != '\0')
        {
            if (j >= nlen || nm[j] != (uint8_t)w[j])
            {
                ok = 0;
                break;
            }
            j++;
        }
        if (ok && (nlen == j || (nlen > j && nm[j] == '@')))
            return tab[i].kind;
    }
    return FP_OTHER;
}

#endif /* TIMEBASE_SCAN_H */
