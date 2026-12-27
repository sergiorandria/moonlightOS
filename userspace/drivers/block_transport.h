/*
 * block_transport.h - target virtio-mmio queue setup, chain programming and drain.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_TRANSPORT_H
#define BLOCK_TRANSPORT_H

/* --- Target virtio-mmio transport (__riscv only) ---
 * Real split virtqueue 0: 3 descriptors per request (header/data/status).
 * Control structures live in driver-owned static memory (DMA-visible on the
 * identity-mapped bring-up kernel; a future driver compartment maps the same
 * pages for the device via its IOMMU cap). Host-sim keeps the sim hooks. */
#ifdef __riscv
#define BLK_WANT_DESC 192u /* 64 slots x 3 */
static struct vring_desc *b_desc;
static struct vring_avail_q *b_avail;
static volatile struct vring_used_q *b_used;
static uint16_t b_ndesc;
static uint16_t b_seen;
static uint16_t b_ring_cap;
static uint8_t b_leg_mem[8192] __attribute__((aligned(4096)));
static struct vring_desc b_mod_desc[BLK_WANT_DESC] __attribute__((aligned(16)));
static struct vring_avail_q b_mod_avail __attribute__((aligned(2)));
static volatile struct vring_used_q b_mod_used __attribute__((aligned(4096)));
static uint8_t blk_req_hdr[BLK_QSIZE][16];
static uint8_t blk_req_status[BLK_QSIZE];
/* Triple-index freelist + owner table (triple -> shadow slot, -1 = free). */
static uint8_t b_desc_free[BLK_QSIZE];
static uint16_t b_desc_n;
static int b_owner[BLK_QSIZE];

static bool block_transport_probe(void)
{
    volatile uint32_t *regs = blk_regs;
    int legacy = 0;
    if (vmm_probe(regs, VIRTIO_DEV_BLK, &legacy) != ERR_OK)
        return false;
    vmm_begin(regs);
    if (vmm_feat_ok(regs, legacy) != ERR_OK)
    {
        vmm_fail(regs);
        return false;
    }
    uint16_t n = 0;
    if (legacy)
        n = vmm_setup_leg(regs, 0, BLK_WANT_DESC, b_leg_mem, &b_desc, &b_avail, &b_used);
    else
        n = vmm_setup_mod(regs, 0, BLK_WANT_DESC, b_mod_desc, &b_mod_avail, &b_mod_used);
    if (n < 3u)
    {
        vmm_fail(regs);
        return false;
    }
    vmm_ready(regs);
    b_ndesc = n;
    b_ring_cap = n / 3u;
    if (b_ring_cap > BLK_QSIZE)
        b_ring_cap = BLK_QSIZE;
    b_seen = 0;
    b_desc_n = 0;
    for (uint16_t i = 0; i < b_ring_cap; i++)
    {
        b_desc_free[b_desc_n++] = (uint8_t)i;
        b_owner[i] = -1;
    }
    return true;
}

/* Program one request chain for shadow slot s (triple t already popped). */
static void block_chain_program(uint16_t s, uint8_t t, uintptr_t paddr, size_t len, uint8_t is_write)
{
    uint32_t type = is_write ? VIRTIO_BLK_T_OUT : VIRTIO_BLK_T_IN;
    uint64_t sector = blk_q[s].sector;
    blk_req_hdr[s][0] = (uint8_t)(type & 0xffu);
    blk_req_hdr[s][1] = (uint8_t)((type >> 8) & 0xffu);
    blk_req_hdr[s][2] = (uint8_t)((type >> 16) & 0xffu);
    blk_req_hdr[s][3] = (uint8_t)((type >> 24) & 0xffu);
    blk_req_hdr[s][4] = blk_req_hdr[s][5] = blk_req_hdr[s][6] = blk_req_hdr[s][7] = 0;
    for (int i = 0; i < 8; i++)
        blk_req_hdr[s][8 + i] = (uint8_t)((sector >> (8 * i)) & 0xffu);
    blk_req_status[s] = 0xff;
    uint16_t d = (uint16_t)t * 3u;
    b_desc[d].addr = (uint64_t)(uintptr_t)&blk_req_hdr[s][0];
    b_desc[d].len = 16;
    b_desc[d].flags = VRING_DESC_F_NEXT;
    b_desc[d].next = (uint16_t)(d + 1u);
    b_desc[d + 1].addr = (uint64_t)paddr;
    b_desc[d + 1].len = (uint32_t)len;
    b_desc[d + 1].flags = VRING_DESC_F_NEXT | (is_write ? 0u : VRING_DESC_F_WRITE);
    b_desc[d + 1].next = (uint16_t)(d + 2u);
    b_desc[d + 2].addr = (uint64_t)(uintptr_t)&blk_req_status[s];
    b_desc[d + 2].len = 1;
    b_desc[d + 2].flags = VRING_DESC_F_WRITE;
    b_desc[d + 2].next = 0;
    b_owner[t] = (int)s;
    vmm_fence();
    b_avail->ring[b_avail->idx % b_ndesc] = d;
    vmm_fence();
    b_avail->idx++;
    vmm_fence();
    vmm_notify(blk_regs, 0u);
}

/* Drain the used ring into shadow completions (bounded). */
static void block_drain_used(void)
{
    uint32_t n = 0;
    while (b_seen != b_used->idx && n < BLK_MAX_DRAIN)
    {
        struct vring_used_elem e = b_used->ring[b_seen % b_ndesc];
        vmm_fence();
        uint32_t id = e.id;
        if (id < b_ndesc && (id % 3u) == 0u)
        {
            uint8_t t = (uint8_t)(id / 3u);
            if (t < b_ring_cap)
            {
                int s = b_owner[t];
                if (s >= 0 && blk_q[s].in_use && !blk_q[s].done)
                {
                    blk_q[s].done = 1;
                    blk_q[s].status = blk_req_status[s];
                    b_owner[t] = -1;
                    if (b_desc_n < BLK_QSIZE)
                        b_desc_free[b_desc_n++] = t;
                }
            }
        }
        b_seen++;
        n++;
    }
}
#endif /* __riscv */

#endif /* BLOCK_TRANSPORT_H */
