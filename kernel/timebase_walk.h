/*
 * timebase_walk.h - bounded DTB structure-block walk.
 *
 * Verbatim split from timebase.c; included only by timebase.c in
 * the kernel single-TU build. Not standalone: shares tick and
 * DTB scan state defined in earlier unity headers.
 */
#ifndef TIMEBASE_WALK_H
#define TIMEBASE_WALK_H

static void fdt_scan_dtb(const uint8_t *base, unsigned long lo, unsigned long hi,
                         unsigned long strings_lo, unsigned long strings_hi)
{
    unsigned long o = lo;
    unsigned long addr_cells = 2, size_cells = 2; /* QEMU virt defaults */
    int depth = 0;
    int kinds[16];
    unsigned long i;
    for (i = 0; i < 16u; i++)
        kinds[i] = FP_OTHER;
    scan_hz = 0;
    scan_mem_top = 0;
    scan_plic_base = 0;
    scan_uart_base = 0;
    scan_virtio_base = 0;
    scan_rtc_base = 0;
    scan_harts = 0;
    while (o + 4 <= hi) /* bound: structure block size */
    {
        uint32_t tok = fdt_be32(base + o);
        o += 4;
        if (tok == 9u) /* FDT_END */
            break;
        if (tok == 4u) /* FDT_NOP */
            continue;
        if (tok == 1u) /* FDT_BEGIN_NODE: record name, 4-aligned skip */
        {
            unsigned long start = o;
            unsigned long nlen = 0;
            int kind;
            while (o < hi && base[o] != 0 && nlen < 64UL)
            {
                o++;
                nlen++;
            }
            if (o >= hi)
                return;
            kind = fp_node_kind(base + start, nlen);
            /* cpu@N child of /cpus counts one hart (not cpu-map). */
            if (depth >= 1 && kinds[depth - 1] == FP_CPUS && nlen >= 4UL &&
                base[start] == 'c' && base[start + 1] == 'p' && base[start + 2] == 'u' &&
                base[start + 3] == '@')
                scan_harts++;
            if (depth < 16)
                kinds[depth] = kind;
            depth++;
            o = (o + 1UL + 3UL) & ~3UL;
            continue;
        }
        if (tok == 2u) /* FDT_END_NODE */
        {
            if (depth > 0)
                depth--;
            continue;
        }
        if (tok == 3u) /* FDT_PROP: len, nameoff, value */
        {
            uint32_t len, nameoff;
            unsigned long v;
            const uint8_t *nm;
            unsigned long nmmax;
            int kind = FP_OTHER;
            if (o + 8 > hi)
                return;
            len = fdt_be32(base + o);
            nameoff = fdt_be32(base + o + 4);
            o += 8;
            v = o;
            if (v > hi || (unsigned long)len > hi - v)
                return;
            nm = NULL;
            nmmax = 0;
            if ((unsigned long)nameoff < strings_hi - strings_lo)
            {
                nm = base + strings_lo + nameoff;
                nmmax = strings_hi - strings_lo - nameoff;
            }
            if (depth >= 1 && depth <= 16)
                kind = kinds[depth - 1];
            if (nm && len == 4u && scan_hz == 0 &&
                name_eq(nm, nmmax, "timebase-frequency"))
            {
                scan_hz = (uint64_t)fdt_be32(base + v);
            }
            else if (nm && depth == 1 && len == 4u && name_eq(nm, nmmax, "#address-cells"))
            {
                uint32_t c = fdt_be32(base + v);
                if (c >= 1u && c <= 4u)
                    addr_cells = c;
            }
            else if (nm && depth == 1 && len == 4u && name_eq(nm, nmmax, "#size-cells"))
            {
                uint32_t c = fdt_be32(base + v);
                if (c >= 1u && c <= 4u)
                    size_cells = c;
            }
            else if (nm && name_eq(nm, nmmax, "reg") &&
                     (unsigned long)len >= (addr_cells + size_cells) * 4UL)
            {
                uint64_t addr = fdt_cells(base + v, addr_cells);
                if (kind == FP_MEMORY && scan_mem_top == 0)
                {
                    uint64_t sz = fdt_cells(base + v + addr_cells * 4UL, size_cells);
                    scan_mem_top = (addr > (~0ULL - sz)) ? ~0ULL : addr + sz;
                }
                else if (kind == FP_PLIC && scan_plic_base == 0)
                {
                    scan_plic_base = addr;
                }
                else if (kind == FP_UART && scan_uart_base == 0)
                {
                    scan_uart_base = addr;
                }
                else if (kind == FP_VIRTIO &&
                         (scan_virtio_base == 0 || addr < scan_virtio_base))
                {
                    scan_virtio_base = addr;
                }
                else if (kind == FP_RTC && scan_rtc_base == 0)
                {
                    scan_rtc_base = addr;
                }
            }
            o = (v + (unsigned long)len + 3UL) & ~3UL;
            continue;
        }
        return; /* unknown token: stop, keep what we have */
    }
}

#endif /* TIMEBASE_WALK_H */
