/*
 * timebase_envelope.h - DTB header validation and scan entry.
 *
 * Verbatim split from timebase.c; included only by timebase.c in
 * the kernel single-TU build. Not standalone: shares tick and
 * DTB scan state defined in earlier unity headers.
 */
#ifndef TIMEBASE_ENVELOPE_H
#define TIMEBASE_ENVELOPE_H

/* Fixed physical map top: RAM base 0x80000000 + the 32 MB floor
 * (tools/run_qemu.sh MEM comment: highest mapped byte 0x82000000). */
#define V2_RAM_TOP_FLOOR 0x82000000UL

static void fdt_scan(const void *dtb)
{
    const uint8_t *base = (const uint8_t *)dtb;
    uint32_t total, off_struct, off_strings, size_strings, size_struct;

    scan_hz = 0;
    scan_mem_top = 0;
    if (!base)
        return;
    if (fdt_be32(base) != V2_FDT_MAGIC)
        return;
    total = fdt_be32(base + 4);
    if (total < 56u || (unsigned long)total > V2_FDT_MAX_BYTES)
        return;
    off_struct = fdt_be32(base + 8);
    off_strings = fdt_be32(base + 12);
    size_strings = fdt_be32(base + 32);
    size_struct = fdt_be32(base + 36);
    if ((unsigned long)off_struct > (unsigned long)total ||
        (unsigned long)size_struct > (unsigned long)total - off_struct ||
        (unsigned long)off_strings > (unsigned long)total ||
        (unsigned long)size_strings > (unsigned long)total - off_strings)
        return;
    fdt_scan_dtb(base, off_struct, (unsigned long)off_struct + size_struct,
                 off_strings, (unsigned long)off_strings + size_strings);
}

#endif /* TIMEBASE_ENVELOPE_H */
