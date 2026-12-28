/*
 * elf_load_at.h - execute a validated plan at an image base.
 *
 * Verbatim split from elf.c; included only by elf.c in each
 * including single-TU build. Not standalone: shares frame view,
 * page records and loader helpers defined in earlier unity headers.
 */
#ifndef ELF_LOAD_AT_H
#define ELF_LOAD_AT_H

int v2_elf_load_at(const uint8_t *elf_data, size_t elf_size, v2_caps_t *caps, unsigned long cur_tid,
                   uint64_t image_base, uint64_t *out_entry, uint64_t *out_brk)
{
    v2_elf_plan_t plan;
    /* Non-reentrant by design: function-static scratch (32x24 B = 768 B
     * would fit the trap stack, but reentrancy is excluded by a stronger
     * invariant — single hart + handlers run with SIE=0 + halt never
     * returns into the epilogue (see halt-context guard), so no nested
     * trap can re-enter the loader. If the burst-race work ever opens an
     * in-handler SIE window, convert this to caller-provided storage
     * first (burst spec H1/H2). Host tests are single-threaded. */
    static v2_elf_page_t pages[V2_VPN_SLOTS];
    unsigned long npages_done = 0;
    unsigned long i, k;
    int rc;

    if (!caps || !out_entry || !out_brk || !v2_cap_holder_ok(caps, cur_tid))
        return V2_ERR_INVALID;
    rc = v2_elf_plan_at(elf_data, elf_size, image_base, &plan);
    if (rc != V2_OK)
        return rc;

    for (i = 0; i < plan.nseg; i++)
    { /* bound: V2_ELF_MAX_PHNUM */
        const v2_elf_seg_t *s = &plan.seg[i];
        unsigned long rights = v2_elf_rights(s->flags);

        for (k = 0; k < s->npages; k++)
        { /* bound: V2_VPN_SLOTS */
            volatile uint8_t *dst;
            uint64_t page_off = k * PAGE_SIZE;
            uint64_t avail = s->filesz > page_off ? s->filesz - page_off : 0;
            unsigned long n = avail < PAGE_SIZE ? (unsigned long)avail : (unsigned long)PAGE_SIZE;
            unsigned long b;

            /* npages_done < V2_VPN_SLOTS: plan guarantees disjoint pages
             * inside the V2_VPN_SLOTS window. */
            rc = v2_elf_map_page(caps, cur_tid, s->vpn + k, rights, &pages[npages_done]);
            if (rc != V2_OK)
            {
                v2_elf_rollback(caps, cur_tid, pages, npages_done);
                return rc;
            }
            dst = V2_FRAME_PTR(pages[npages_done].frame);
            npages_done++;

            /* Zero the page (BSS tail, padding), then copy this page's
             * slice of the file range. The slice is bounded by filesz,
             * which the plan checked against the image size. */
            for (b = 0; b < PAGE_SIZE; b++)
                dst[b] = 0;
            for (b = 0; b < n; b++)
                dst[b] = elf_data[s->offset + page_off + b];
        }
    }

    *out_entry = plan.entry;
    *out_brk = plan.brk;
    return V2_OK;
}

#endif /* ELF_LOAD_AT_H */
