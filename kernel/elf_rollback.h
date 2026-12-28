/*
 * elf_rollback.h - undo recorded pages on load failure.
 *
 * Verbatim split from elf.c; included only by elf.c in each
 * including single-TU build. Not standalone: shares frame view,
 * page records and loader helpers defined in earlier unity headers.
 */
#ifndef ELF_ROLLBACK_H
#define ELF_ROLLBACK_H

/* Undo the first n recorded pages: unmap, drop the cap, free the frame. */
static void v2_elf_rollback(v2_caps_t *caps, unsigned long tid, const v2_elf_page_t *pages, unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++)
    { /* bound: V2_VPN_SLOTS */
        (void)v2_unmap(caps, tid, pages[i].vpn);
        caps->caps[tid][pages[i].slot].valid = 0;
        frame_release(pages[i].frame);
    }
}

#endif /* ELF_ROLLBACK_H */
