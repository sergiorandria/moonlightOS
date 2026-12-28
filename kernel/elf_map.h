/*
 * elf_map.h - allocate, specialize and map one segment page.
 *
 * Verbatim split from elf.c; included only by elf.c in each
 * including single-TU build. Not standalone: shares frame view,
 * page records and loader helpers defined in earlier unity headers.
 */
#ifndef ELF_MAP_H
#define ELF_MAP_H

/* Allocate a frame, specialize its fresh RW cap to the segment rights
 * (the kernel is the allocator authority; minting X from RW would fail
 * closed, so attenuation is not used), and map it at vpn. On success the
 * page is recorded in *pg for rollback. */
static int v2_elf_map_page(v2_caps_t *caps, unsigned long tid, unsigned long vpn, unsigned long rights,
                           v2_elf_page_t *pg)
{
    int slot;

    if (!caps || !pg)
        return V2_ERR_INVALID;
    if (rights == 0 || (rights & ~V2_RIGHT_MEM_MASK) != 0)
        return V2_ERR_INVALID;
    if ((rights & V2_RIGHT_W) && (rights & V2_RIGHT_X))
        return V2_ERR_INVALID; /* W^X */
    if (vpn >= (unsigned long)V2_VPN_SLOTS)
        return V2_ERR_INVALID;
    if (v2_vm_find(caps, tid, vpn) >= 0)
        return V2_ERR_INVALID; /* duplicate vpn: fail before allocating */

    slot = frame_alloc_slot(caps, tid);
    if (slot < 0)
        return slot;
    if (slot >= V2_CAP_SLOTS)
    {
        /* Allocator contract broken: no slot to drop, nothing to name the
         * frame by. Fail closed (the frame stays with its owner and is
         * reclaimed when that thread's qube is destroyed). */
        return V2_ERR_OVERFLOW;
    }
    caps->caps[tid][slot].rights = rights;
    pg->vpn = vpn;
    pg->slot = (unsigned long)slot;
    pg->frame = caps->caps[tid][slot].obj;

    if (v2_map(caps, tid, (unsigned long)slot, vpn) != V2_OK)
    {
        /* Mapping table full: drop the cap and give the frame back so no
         * half-mapped state and no leaked frame survive. */
        caps->caps[tid][slot].valid = 0;
        frame_release(pg->frame);
        return V2_ERR_OVERFLOW;
    }
    return V2_OK;
}

#endif /* ELF_MAP_H */
