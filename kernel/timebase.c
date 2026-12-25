/* timebase.c - rdtime frequency from the DTB (was: hardcoded 10 MHz).
 *
 * OpenSBI passes the flattened device tree in a1 (_start preserves it into
 * kboot). QEMU virt always reports timebase-frequency = 10000000, which is
 * why the hardcoded TICK_DELTA worked there and nowhere else by
 * construction: on real hardware rdtime commonly runs at the core clock,
 * so every rdtime budget and the scheduler quantum scaled wrong by the
 * ratio core_freq/10MHz. This TU parses just that one property out of the
 * DTB structure block (bounded token walk, totalsize-validated) before
 * paging exists, and exposes hz + the 100 ms scheduler delta. Any parse
 * failure leaves the historical 10 MHz default in place. */
#include <stdint.h>

#include "kinternal.h"

#define V2_TIMEBASE_DEFAULT_HZ 10000000UL
#define V2_FDT_MAGIC 0xd00dfeedu
#define V2_FDT_MAX_BYTES (16UL * 1024UL * 1024UL)

static uint64_t tick_hz = V2_TIMEBASE_DEFAULT_HZ;

static uint32_t fdt_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int name_eq(const uint8_t *s, unsigned long maxlen, const char *want)
{
    unsigned long i = 0;
    while (want[i] != '\0')
    {
        if (i >= maxlen || s[i] != (uint8_t)want[i])
            return 0;
        i++;
    }
    return 1;
}

/* Walk the structure block until FDT_END or the first timebase-frequency
 * property. Every offset is checked against the block end before use;
 * the offset strictly increases each iteration, so the walk terminates. */
static uint64_t fdt_scan_timebase(const uint8_t *base, unsigned long lo, unsigned long hi,
                                  unsigned long strings_lo, unsigned long strings_hi)
{
    unsigned long o = lo;
    while (o + 4 <= hi) /* bound: structure block size */
    {
        uint32_t tok = fdt_be32(base + o);
        o += 4;
        if (tok == 9u) /* FDT_END */
            break;
        if (tok == 4u) /* FDT_NOP */
            continue;
        if (tok == 1u) /* FDT_BEGIN_NODE: skip NUL-terminated name, 4-aligned */
        {
            while (o < hi && base[o] != 0)
                o++;
            if (o >= hi)
                return 0;
            o++;
            o = (o + 3UL) & ~3UL;
            continue;
        }
        if (tok == 2u) /* FDT_END_NODE */
            continue;
        if (tok == 3u) /* FDT_PROP: len, nameoff, value */
        {
            uint32_t len, nameoff;
            unsigned long v;
            if (o + 8 > hi)
                return 0;
            len = fdt_be32(base + o);
            nameoff = fdt_be32(base + o + 4);
            o += 8;
            v = o;
            if (v > hi || (unsigned long)len > hi - v)
                return 0;
            if ((unsigned long)nameoff < strings_hi - strings_lo &&
                name_eq(base + strings_lo + nameoff, strings_hi - strings_lo - nameoff,
                        "timebase-frequency") &&
                len == 4u)
            {
                uint32_t hz = fdt_be32(base + v);
                if (hz != 0u)
                    return (uint64_t)hz;
            }
            o = (v + (unsigned long)len + 3UL) & ~3UL;
            continue;
        }
        return 0; /* unknown token: stop, keep default */
    }
    return 0;
}

static uint64_t fdt_timebase_hz(const void *dtb)
{
    const uint8_t *base = (const uint8_t *)dtb;
    uint32_t total, off_struct, off_strings, size_strings, size_struct;

    if (!base)
        return 0;
    if (fdt_be32(base) != V2_FDT_MAGIC)
        return 0;
    total = fdt_be32(base + 4);
    if (total < 56u || (unsigned long)total > V2_FDT_MAX_BYTES)
        return 0;
    off_struct = fdt_be32(base + 8);
    off_strings = fdt_be32(base + 12);
    size_strings = fdt_be32(base + 32);
    size_struct = fdt_be32(base + 36);
    if ((unsigned long)off_struct > (unsigned long)total ||
        (unsigned long)size_struct > (unsigned long)total - off_struct ||
        (unsigned long)off_strings > (unsigned long)total ||
        (unsigned long)size_strings > (unsigned long)total - off_strings)
        return 0;
    return fdt_scan_timebase(base, off_struct, (unsigned long)off_struct + size_struct,
                             off_strings, (unsigned long)off_strings + size_strings);
}

void v2_timebase_init_from_dtb(const void *dtb)
{
    uint64_t hz = fdt_timebase_hz(dtb);
    if (hz != 0)
        tick_hz = hz;
    kputs("TIMEBASE: ");
    kputdec((unsigned long)tick_hz);
    kputs(" Hz\n");
}

uint64_t v2_tick_hz(void) { return tick_hz; }

/* Scheduler tick: 100 ms of rdtime counts, whatever the timebase. */
uint64_t v2_tick_delta(void)
{
    uint64_t d = tick_hz / 10UL;
    return d != 0 ? d : 1UL;
}
