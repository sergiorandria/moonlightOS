/* timebase.c - rdtime frequency from the DTB (was: hardcoded 10 MHz).
 *
 * OpenSBI passes the flattened device tree in a1 (_start preserves it into
 * kboot). QEMU virt always reports timebase-frequency = 10000000, which is
 * why the hardcoded TICK_DELTA worked there and nowhere else by
 * construction: on real hardware rdtime commonly runs at the core clock,
 * so every rdtime budget and the scheduler quantum scaled wrong by the
 * ratio core_freq/10MHz. This TU parses just that one property out of the
 * DTB structure block (bounded token walk, totalsize-validated) before
 * paging exists, and exposes hz + the 10 ms scheduler delta. Any parse
 * failure leaves the historical 10 MHz default in place. */
#include <stddef.h>
#include <stdint.h>

#include "dev.h" /* UART_MMIO_PHYS expected value */
#include "kinternal.h"

#define V2_TIMEBASE_DEFAULT_HZ 10000000UL
#define V2_FDT_MAGIC 0xd00dfeedu
#define V2_FDT_MAX_BYTES (16UL * 1024UL * 1024UL)

static uint64_t tick_hz = V2_TIMEBASE_DEFAULT_HZ;

/* DTB-authoritative platform bases (defaults: QEMU virt constants).
 * Set from the DTB scan in v2_timebase_init_from_dtb before any
 * device discovery runs. */
unsigned long v2_plic_base_v = PLIC_BASE;
unsigned long v2_uart_base_v = UART_MMIO_PHYS;
unsigned long v2_virtio_base_v = VIRTIO0_BASE;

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
    FP_CPUS
};

static int fp_node_kind(const uint8_t *nm, unsigned long nlen)
{
    /* prefix match at @ or end-of-name */
    struct {
        const char *s;
        int kind;
    } tab[6] = {{"memory", FP_MEMORY}, {"plic", FP_PLIC}, {"uart", FP_UART},
                {"serial", FP_UART}, {"virtio_mmio", FP_VIRTIO}, {"cpus", FP_CPUS}};
    unsigned long i;
    /* QEMU virt names the PLIC node interrupt-controller@c000000 (the
     * per-cpu intc child is plain "interrupt-controller" without @). */
    if (nlen > 20UL && nm[20] == '@' && name_eq(nm, 20u, "interrupt-controller"))
        return FP_PLIC;
    for (i = 0; i < 6u; i++) /* bound: table size */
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
            }
            o = (v + (unsigned long)len + 3UL) & ~3UL;
            continue;
        }
        return; /* unknown token: stop, keep what we have */
    }
}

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
        if (scan_harts > 1u)
        {
            kputs("PLATFORM: warn harts=");
            kputdec(scan_harts);
            kputs(" (all schedule under BKL)\n");
        }
    }
}

uint64_t v2_tick_hz(void) { return tick_hz; }

/* Hart count from the DTB /cpus scan (0 = unknown: single-hart assumed). */
unsigned long v2_hart_count(void) { return scan_harts; }

/* Scheduler tick: 10 ms of rdtime counts, whatever the timebase.
 * (100 ms until the SMP entry/BKL fixes landed; the 10 ms gui fault
 * loop that forced 100 ms did not reproduce after them - soak-verified
 * smp1/smp2 boots, 2026-12-27.) */
uint64_t v2_tick_delta(void)
{
    uint64_t d = tick_hz / 100UL;
    return d != 0 ? d : 1UL;
}

/* Top of RAM from the DTB /memory scan (0 = unknown). */
uint64_t v2_mem_top(void) { return scan_mem_top; }
