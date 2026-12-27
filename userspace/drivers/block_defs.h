/*
 * block_defs.h - constants, cap/request/stat types and MMIO slot probe.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_DEFS_H
#define BLOCK_DEFS_H

#define VIRTIO_BLK_T_IN 0
#define VIRTIO_BLK_T_OUT 1
#define BLK_SECTOR 512u
#define BLK_QSIZE 64u
#define BLK_MAX_BYTES (128u * BLK_SECTOR) /* 64K per request */
#define BLK_MAX_DRAIN BLK_QSIZE
/* 256M virtual disk image (tools/run_qemu.sh): 256*1024*1024/512 sectors. */
#define BLK_DISK_MB 256u
#define BLK_DISK_SECTORS 524288u
#define BLK_DEFAULT_SECTORS BLK_DISK_SECTORS

typedef struct
{
    uintptr_t mmio_base;
    size_t mmio_len;
    uint32_t irq;
} blk_caps_t;

/* virtio-blk device ID (QEMU riscv-virt); slot layout (8 transports at
 * 0x10001000+i*0x1000, PLIC IRQ slot+1) is knowledge for mem_server when it
 * mints per-slot Frame caps, never an address the driver dereferences
 * itself. A driver that scans physical MMIO would self-authorize access
 * outside its granted caps and break the microkernel least-privilege
 * boundary (cf. V2_DESIGN lesson 6: no ambient authority). */
#define BLK_PROBE_DEV_BLK VIRTIO_DEV_BLK

/* Validate one mem_server-minted MMIO candidate as the virtio-blk
 * transport. Read-only (magic/version/device-ID via vmm_probe, no STATUS
 * writes, no feature negotiation, no queue setup), bounded to the
 * candidate's own Frame cap. On success fills *out (one 4K page window,
 * PLIC line already set by the minter) and returns true; false on host-sim
 * (no MMIO), on NULL args, on short windows, or when the device is not
 * virtio-blk.
 * NOTE: out->irq is taken from the candidate as minted (slot+1 on
 * riscv-virt); this function never derives IRQ lines from raw addresses. */
bool block_probe_slot(const blk_caps_t *cand, blk_caps_t *out)
{
    if (!cand || !out)
        return false;
    if (cand->mmio_len < 0x1000)
        return false;
#ifdef __riscv
    {
        volatile uint32_t *regs = NULL;
#ifdef __CHERI_PURE_CAPABILITY__
        __capability void *cap = (__capability void *)cand->mmio_base;
        if (!__builtin_cheri_tag_get(cap))
            return false;
        if (__builtin_cheri_length_get(cap) < 0x1000)
            return false;
        regs = (__capability volatile uint32_t *)cap;
#else
        if (cand->mmio_base < 0x10000000 || cand->mmio_base + (uintptr_t)0x1000 > (uintptr_t)0x20000000)
            return false;
        regs = (volatile uint32_t *)cand->mmio_base;
#endif
        {
            int legacy = 0;
            if (vmm_probe(regs, BLK_PROBE_DEV_BLK, &legacy) != ERR_OK)
                return false;
        }
        *out = *cand;
        out->mmio_len = 0x1000;
        return true;
    }
#else
    (void)cand;
    (void)out;
    return false;
#endif
}

#endif /* BLOCK_DEFS_H */
