/*
 * block_host.h - host-sim request chain, drain and device emulation.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_HOST_H
#define BLOCK_HOST_H

#if !defined(__riscv)
/* Program one host request chain for shadow slot s (triple t popped). */
static bool block_host_chain(uint16_t s, uint8_t t, uintptr_t paddr, size_t len, uint8_t is_write)
{
    uint32_t type = is_write ? VIRTIO_BLK_T_OUT : VIRTIO_BLK_T_IN;
    uint64_t sector = blk_q[s].sector;
    uint16_t d;

    if (t >= BLK_QSIZE || s >= BLK_QSIZE)
        return false;
    h_hdr[s][0] = (uint8_t)(type & 0xffu);
    h_hdr[s][1] = (uint8_t)((type >> 8) & 0xffu);
    h_hdr[s][2] = (uint8_t)((type >> 16) & 0xffu);
    h_hdr[s][3] = (uint8_t)((type >> 24) & 0xffu);
    h_hdr[s][4] = h_hdr[s][5] = h_hdr[s][6] = h_hdr[s][7] = 0;
    for (int i = 0; i < 8; i++)
        h_hdr[s][8 + i] = (uint8_t)((sector >> (8 * i)) & 0xffu);
    h_status[s] = 0xff;
    d = (uint16_t)t * 3u;
    h_desc[d].addr = (uint64_t)(uintptr_t)&h_hdr[s][0];
    h_desc[d].len = 16;
    h_desc[d].flags = VRING_DESC_F_NEXT;
    h_desc[d].next = (uint16_t)(d + 1u);
    h_desc[d + 1u].addr = (uint64_t)paddr;
    h_desc[d + 1u].len = (uint32_t)len;
    h_desc[d + 1u].flags = VRING_DESC_F_NEXT | (is_write ? 0u : VRING_DESC_F_WRITE);
    h_desc[d + 1u].next = (uint16_t)(d + 2u);
    h_desc[d + 2u].addr = (uint64_t)(uintptr_t)&h_status[s];
    h_desc[d + 2u].len = 1;
    h_desc[d + 2u].flags = VRING_DESC_F_WRITE;
    h_desc[d + 2u].next = 0;
    h_owner[t] = (int)s;
    h_avail.ring[h_avail.idx % VMM_QCAP] = d;
    h_avail.idx++;
    return true;
}

/* Drain the host used ring into shadow completions (bounded). */
static void block_host_drain(void)
{
    uint32_t n = 0;
    while (h_seen != h_used.idx && n < BLK_MAX_DRAIN)
    {
        struct vring_used_elem e = h_used.ring[h_seen % VMM_QCAP];
        uint32_t id = e.id;
        if (id < (uint32_t)BLK_HOST_TRIPLES * 3u && (id % 3u) == 0u)
        {
            uint8_t t = (uint8_t)(id / 3u);
            if (t < BLK_QSIZE)
            {
                int s = h_owner[t];
                if (s >= 0 && s < (int)BLK_QSIZE && blk_q[s].in_use && !blk_q[s].done)
                {
                    blk_q[s].done = 1;
                    blk_q[s].status = h_status[s];
                    h_owner[t] = -1;
                    if (h_free_n < BLK_QSIZE)
                        h_free[h_free_n++] = t;
                }
            }
        }
        h_seen++;
        n++;
    }
}

/* Virtual device step: complete up to n owned requests through the used
 * ring (status byte per request) and raise ISTATUS. Returns completed. */
static uint16_t block_device_emulate(uint16_t n, uint8_t status)
{
    uint16_t done = 0;
    for (uint16_t i = 0; i < BLK_QSIZE && done < n; i++)
    {
        if (blk_q[i].in_use && !blk_q[i].done)
        {
            /* The triple owning this slot must still be live. */
            bool owned = false;
            for (uint16_t t = 0; t < BLK_QSIZE; t++)
            {
                if (h_owner[t] == (int)i)
                {
                    h_status[i] = status;
                    h_used.ring[h_used.idx % VMM_QCAP].id = (uint32_t)t * 3u;
                    h_used.ring[h_used.idx % VMM_QCAP].len = (uint32_t)blk_q[i].len;
                    h_used.idx++;
                    owned = true;
                    break;
                }
            }
            if (owned)
                done++;
        }
    }
    if (done > 0)
        host_blk_regs[VMM_ISTATUS / 4u] |= 1u; /* used-ring update pending */
    return done;
}
#endif

#endif /* BLOCK_HOST_H */
