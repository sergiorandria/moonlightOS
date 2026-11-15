/* kernel/elf.h - ELF64 loader interface + the pure validation front end.
 *
 * v2_elf_plan() is the whole trust boundary for an ELF image: it parses and
 * bounds-checks the header and every PT_LOAD, and produces a plan the
 * loader executes without re-reading untrusted fields. It is pure C (no
 * asm, no MMIO, no allocation), so tests/test_elf.c runs it under
 * ASan/UBSan against malformed and randomly mutated images.
 *
 * Every size/offset comparison is written in subtraction form
 * (a <= limit && b <= limit - a): a + b can wrap on 64-bit fields, and a
 * wrapped sum used to pass the old `a + b > size` checks.
 *
 * Rejected up front (fail-closed, nothing allocated):
 *   - bad magic / class / endianness / version / type / machine
 *   - program-header table outside the file, wrong entry size, >8 entries
 *   - PT_LOAD with file range outside the image or filesz > memsz
 *   - PT_LOAD below the frame window, unaligned, or past V2_VPN_SLOTS
 *   - PT_LOAD with no permission bits, or W+X
 *   - overlapping PT_LOADs (two segments claiming one page)
 *   - an entry point that is not inside file-backed bytes of an X segment
 */
#ifndef V2_ELF_H
#define V2_ELF_H

#include <stddef.h>
#include <stdint.h>

#include "caps.h"
#include "ipc.h"

/* System constants */
#define PAGE_SIZE 4096UL
#define PAGE_MASK (PAGE_SIZE - 1)

/* ELF64 constants */
#define ELF_MAGIC 0x464C457FUL /* "\x7FELF" in little-endian */
#define ELF_CLASS_64 2
#define ELF_DATA_LSB 1
#define ELF_VERSION 1
#define ELF_OSABI_NONE 0
#define ELF_TYPE_EXEC 2
#define ELF_TYPE_DYN 3
#define ELF_MACHINE_RISCV 243
#define ELF_PT_LOAD 1

#define ELF_PF_X 1
#define ELF_PF_W 2
#define ELF_PF_R 4

/* Program headers examined per image (also bounds the plan). 16 rather than
 * 8 because a real Linux static-PIE image carries PHDR, four LOADs, TLS,
 * DYNAMIC, GNU_RELRO/STACK, ... - 11 is ordinary. The bound exists to keep
 * the plan's segment array fixed-size, not to encode an opinion about
 * legitimate linkers. */
#define V2_ELF_MAX_PHNUM 16

typedef struct {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} __attribute__((packed)) elf_phdr_t;

typedef struct {
    uint8_t e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} __attribute__((packed)) elf_ehdr_t;

/* One validated PT_LOAD. vpn is the frame-window index (VA = V2_U_END +
 * vpn*4096), npages the page count; both are already range-checked. */
typedef struct {
    uint64_t vaddr;
    uint64_t memsz;
    uint64_t offset;
    uint64_t filesz;
    unsigned long vpn;
    unsigned long npages;
    uint32_t flags;
} v2_elf_seg_t;

typedef struct {
    v2_elf_seg_t seg[V2_ELF_MAX_PHNUM];
    unsigned long nseg;
    uint64_t entry;
    uint64_t brk;  /* page-aligned end of the writable segments (0 if none) */
    uint64_t base; /* image_base the plan was built for (0 = in-place) */
} v2_elf_plan_t;

/* ELF_CHECK caller-argument gate (R1.8/K4). V2_INV_ELF_CHECK hands a user
 * pointer and count straight to v2_elf_ok(), which then indexes ph[i] for
 * i < n — an unbounded S-mode read of whatever address the caller passed.
 * Before any dereference, require 1..V2_ELF_MAX_PHNUM entries and a span
 * wholly inside the caller's mapped frame window on an 8-byte boundary:
 * v2_recv_range_ok() enforces alignment + window, and sizeof(v2_phdr_t) is
 * a multiple of 8 so the word count is exact. Fail closed (0 = reject).
 * ELF_MAP already applies the same discipline to its own argument. */
static inline int v2_elf_check_args(uintptr_t ph, unsigned long n)
{
    if (n < 1 || n > (unsigned long)V2_ELF_MAX_PHNUM)
        return 0;
    return v2_recv_range_ok(ph, n * (sizeof(v2_phdr_t) / 8));
}

/* Memory rights for an ELF p_flags word (R/W/X only). */
static inline unsigned long v2_elf_rights(uint32_t flags)
{
    unsigned long r = 0;
    if (flags & ELF_PF_R)
        r |= V2_RIGHT_R;
    if (flags & ELF_PF_W)
        r |= V2_RIGHT_W;
    if (flags & ELF_PF_X)
        r |= V2_RIGHT_X;
    return r;
}

/* Validate an ELF image and build its load plan. V2_OK or V2_ERR_INVALID;
 * *out is only meaningful on V2_OK.
 *
 * `image_base` slides the whole image: every PT_LOAD is placed at
 * image_base + page_aligned(p_vaddr) instead of its link-time address. That
 * is what a Linux personality needs, because a native rv64 toolchain links
 * user images at low VAs (0x10000, medlow code model) while this kernel's
 * user window starts at V2_U_END. Only ET_DYN images may be slid: a
 * position-independent image carries its own relocations and applies the
 * base we hand it through AT_PHDR. An ET_EXEC image would keep its absolute
 * link-time addresses in its instructions, so sliding it would silently
 * break it - hence image_base != 0 with ET_EXEC is refused.
 * Native compartments pass 0 and get the historical in-place behaviour. */
static inline int v2_elf_plan_at(const uint8_t *data, size_t size, uint64_t image_base, v2_elf_plan_t *out)
{
    const elf_ehdr_t *eh;
    const elf_phdr_t *ph;
    unsigned long i, j;
    int entry_ok = 0;

    if (!data || !out)
        return V2_ERR_INVALID;
    out->nseg = 0;
    out->entry = 0;
    out->brk = 0;
    out->base = image_base;
    if (size < sizeof(elf_ehdr_t))
        return V2_ERR_INVALID;
    eh = (const elf_ehdr_t *)data; /* packed: alignment 1, no cast hazard */

    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F')
        return V2_ERR_INVALID;
    if (eh->e_ident[4] != ELF_CLASS_64 || eh->e_ident[5] != ELF_DATA_LSB ||
        eh->e_ident[6] != ELF_VERSION || eh->e_ident[7] != ELF_OSABI_NONE)
        return V2_ERR_INVALID;
    if ((eh->e_type != ELF_TYPE_EXEC && !(eh->e_type == ELF_TYPE_DYN && image_base != 0)) ||
        eh->e_machine != ELF_MACHINE_RISCV || eh->e_version != ELF_VERSION)
        return V2_ERR_INVALID;
    if (eh->e_phentsize != sizeof(elf_phdr_t))
        return V2_ERR_INVALID;
    if (eh->e_phnum < 1 || eh->e_phnum > V2_ELF_MAX_PHNUM)
        return V2_ERR_INVALID;
    /* Table inside the file, overflow-safe (e_phoff is attacker-sized). */
    if (eh->e_phoff > size ||
        (size - (size_t)eh->e_phoff) / sizeof(elf_phdr_t) < eh->e_phnum)
        return V2_ERR_INVALID;
    ph = (const elf_phdr_t *)(data + eh->e_phoff);

    for (i = 0; i < eh->e_phnum; i++) { /* bound: V2_ELF_MAX_PHNUM */
        const elf_phdr_t *p = &ph[i];
        v2_elf_seg_t *s;
        unsigned long vpn_start, npages;
        uint64_t vaddr_page, va, seg_len;

        if (p->p_type != ELF_PT_LOAD)
            continue;
        if (p->p_filesz > p->p_memsz)
            return V2_ERR_INVALID;
        if (p->p_offset > size || p->p_filesz > size - (size_t)p->p_offset)
            return V2_ERR_INVALID;
        if ((p->p_flags & (ELF_PF_W | ELF_PF_X)) == (ELF_PF_W | ELF_PF_X))
            return V2_ERR_INVALID; /* W^X */
        if ((p->p_flags & (ELF_PF_R | ELF_PF_W | ELF_PF_X)) == 0)
            return V2_ERR_INVALID; /* a segment nobody can touch is a bug */
        if (p->p_align == 0 || (p->p_align & (p->p_align - 1)) != 0)
            return V2_ERR_INVALID; /* alignment must be a power of 2 */
        /* The ELF rule is congruence, not page alignment: a linker may place
         * a segment at 0x32c0 with file offset 0x22c0 (same page offset). The
         * old "p_vaddr must be page-aligned" check held only because our own
         * linker script made it so; real Linux images (static PIE) do not. */
        if ((p->p_vaddr & PAGE_MASK) != (p->p_offset & PAGE_MASK))
            return V2_ERR_INVALID;
        if (p->p_memsz == 0)
            continue; /* maps nothing */
        if (p->p_memsz > (uint64_t)V2_VPN_SLOTS * PAGE_SIZE)
            return V2_ERR_OVERFLOW;
        vaddr_page = p->p_vaddr & ~(uint64_t)PAGE_MASK;
        if (vaddr_page > ~(uint64_t)0 - image_base)
            return V2_ERR_INVALID; /* slid address wraps */
        va = image_base + vaddr_page;
        if (va < (uint64_t)V2_U_END)
            return V2_ERR_INVALID;
        /* Page count covers the leading offset inside the first page. */
        seg_len = p->p_memsz + (p->p_vaddr & PAGE_MASK);
        if (seg_len > (uint64_t)V2_VPN_SLOTS * PAGE_SIZE)
            return V2_ERR_OVERFLOW;
        npages = (unsigned long)((seg_len + PAGE_MASK) >> 12);
        vpn_start = (unsigned long)((va - (uint64_t)V2_U_END) >> 12);
        if (vpn_start >= (unsigned long)V2_VPN_SLOTS ||
            npages > (unsigned long)V2_VPN_SLOTS - vpn_start)
            return V2_ERR_OVERFLOW;

        s = &out->seg[out->nseg];
        s->vaddr = va;
        s->memsz = p->p_memsz;
        /* Page-aligned file slice: the loader copies [offset, offset+filesz)
         * into the pages starting at `va`, so both ends move together. */
        s->offset = p->p_offset & ~(uint64_t)PAGE_MASK;
        s->filesz = p->p_filesz + (p->p_offset & PAGE_MASK);
        s->vpn = vpn_start;
        s->npages = npages;
        s->flags = p->p_flags;
        out->nseg++;

        if (p->p_flags & ELF_PF_W) {
            uint64_t end = va + seg_len; /* both bounded above */
            end = (end + PAGE_MASK) & ~(uint64_t)PAGE_MASK;
            if (end > out->brk)
                out->brk = end;
        }
        if ((p->p_flags & ELF_PF_X) && eh->e_entry >= p->p_vaddr &&
            eh->e_entry - p->p_vaddr < p->p_filesz)
            entry_ok = 1;
    }

    if (out->nseg == 0 || !entry_ok || (eh->e_entry & 1UL) != 0)
        return V2_ERR_INVALID;
    if (image_base > ~(uint64_t)0 - eh->e_entry)
        return V2_ERR_INVALID;
    out->entry = image_base + eh->e_entry;

    /* Overlap: two PT_LOADs must never claim the same page. */
    for (i = 0; i < out->nseg; i++) { /* bound: V2_ELF_MAX_PHNUM^2 */
        for (j = i + 1; j < out->nseg; j++) {
            const v2_elf_seg_t *a = &out->seg[i];
            const v2_elf_seg_t *b = &out->seg[j];
            if (a->vpn < b->vpn + b->npages && b->vpn < a->vpn + a->npages)
                return V2_ERR_INVALID;
        }
    }
    return V2_OK;
}

/* Is this image a static PIE (ET_DYN)?
 *
 * That is the only kind that may - and must - be slid. Its link-time
 * addresses are 0-based, so the loader's base is what places it; an ET_EXEC
 * keeps its link-time addresses and v2_elf_plan_at rejects it at a nonzero
 * base, because a stock rv64 medlow image carries absolute addresses that no
 * relocation table can fix. */
static inline int v2_elf_is_pie(const uint8_t *data, size_t size)
{
    const elf_ehdr_t *eh = (const elf_ehdr_t *)data;
    if (!data || size < sizeof(elf_ehdr_t))
        return 0;
    return eh->e_type == ELF_TYPE_DYN;
}

/* In-place plan: the historical entry point, what every native compartment
 * uses. Kept as a wrapper so the (many) existing callers and tests do not
 * change meaning. */
static inline int v2_elf_plan(const uint8_t *data, size_t size, v2_elf_plan_t *out)
{
    return v2_elf_plan_at(data, size, 0, out);
}

/* Where the program headers land in the child's address space, for
 * AT_PHDR. A static libc reads auxv[AT_PHDR]/[AT_PHNUM]/[AT_PHENT] to find
 * PT_TLS and set up thread-local storage; without them musl dies before
 * main(), so this is part of the loading contract, not a nicety. The
 * phdrs are only addressable because the segment that contains file offset
 * `e_phoff` is mapped - Linux guarantees the same, and our loader zeroes
 * and copies exactly what that segment covers. Returns 0 when no PT_LOAD
 * covers the phdr table (then no AT_PHDR is emitted and the program is on
 * its own, which is honest). */
static inline int v2_elf_phdr_va(const uint8_t *data, size_t size, uint64_t image_base, uint64_t *out_va,
                                 uint64_t *out_phent, uint64_t *out_phnum)
{
    const elf_ehdr_t *eh = (const elf_ehdr_t *)data;
    const elf_phdr_t *ph;
    uint64_t i;
    if (!data || !out_va || !out_phent || !out_phnum || size < sizeof(elf_ehdr_t))
        return 0;
    if (eh->e_phentsize != sizeof(elf_phdr_t) || eh->e_phnum < 1 || eh->e_phnum > V2_ELF_MAX_PHNUM)
        return 0;
    if (eh->e_phoff > size || (size - (size_t)eh->e_phoff) / sizeof(elf_phdr_t) < eh->e_phnum)
        return 0;
    ph = (const elf_phdr_t *)(data + eh->e_phoff);
    for (i = 0; i < eh->e_phnum; i++) /* bound: V2_ELF_MAX_PHNUM */
    {
        const elf_phdr_t *p = &ph[i];
        uint64_t base, delta;
        if (p->p_type != ELF_PT_LOAD || p->p_filesz == 0)
            continue;
        /* The loader maps a segment from its page-aligned vaddr, so the byte
         * at file offset p_offset is at vaddr page-base + (offset & PAGE_MASK).*/
        base = image_base + (p->p_vaddr & ~(uint64_t)PAGE_MASK);
        if (eh->e_phoff < (p->p_offset & ~(uint64_t)PAGE_MASK))
            continue; /* table starts before this segment */
        delta = eh->e_phoff - (p->p_offset & ~(uint64_t)PAGE_MASK);
        if (delta >= ((p->p_filesz + (p->p_offset & PAGE_MASK) + PAGE_MASK) & ~(uint64_t)PAGE_MASK))
            continue; /* past this segment's file-backed bytes */
        *out_va = base + delta;
        *out_phent = (uint64_t)sizeof(elf_phdr_t);
        *out_phnum = (uint64_t)eh->e_phnum;
        return 1;
    }
    return 0;
}

/* Load an initrd ELF into thread cur_tid's VSpace model (caps + mappings;
 * the caller syncs hardware PTEs). All-or-nothing: on any failure every
 * frame, cap slot and mapping this call created is rolled back. */
int v2_elf_load(const uint8_t *elf_data, size_t elf_size,
                v2_caps_t *caps, unsigned long cur_tid,
                uint64_t *out_entry, uint64_t *out_brk);

/* Same, with the whole image slid to `image_base` (see v2_elf_plan_at).
 * Only a Linux personality passes a nonzero base; a native spawn keeps the
 * in-place loader above, so nothing native changes meaning. */
int v2_elf_load_at(const uint8_t *elf_data, size_t elf_size,
                   v2_caps_t *caps, unsigned long cur_tid,
                   uint64_t image_base,
                   uint64_t *out_entry, uint64_t *out_brk);

#endif /* V2_ELF_H */
