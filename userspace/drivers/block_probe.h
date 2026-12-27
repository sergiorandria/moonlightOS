/*
 * block_probe.h - bound-window and candidate-table probes.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_PROBE_H
#define BLOCK_PROBE_H

/* Report the driver's bound MMIO window as virtio-blk (or not).
 * No scan: this only touches the already-granted window in blk_regs, so it
 * never reaches outside the compartment's caps. NULL out has nowhere to
 * copy the caps, so it returns false (fail closed). On host-sim the window
 * is the host-backed identity regs programmed at init; false before init. */
bool block_probe(blk_caps_t *out)
{
    int legacy = 0;
    if (!out || !blk_regs)
        return false;
#ifdef __riscv
    if (vmm_probe(blk_regs, BLK_PROBE_DEV_BLK, &legacy) != ERR_OK)
        return false;
#else
    if (blk_regs[VMM_MAGIC / 4u] != VIRTIO_MAGIC_VAL)
        return false;
    {
        uint32_t ver = blk_regs[VMM_VERSION / 4u];
        if (ver != 1u && ver != 2u)
            return false;
    }
    if (blk_regs[VMM_DEVICE_ID / 4u] != BLK_PROBE_DEV_BLK)
        return false;
    (void)legacy;
#endif
    *out = caps;
    return true;
}

/* Scan a mem_server-minted candidate table for the virtio-blk slot.
 * Bounded linear scan (n capped to 8, the riscv-virt transport count);
 * each candidate is validated through its own cap via block_probe_slot.
 * False on NULL/empty input and on host-sim (no MMIO there). */
bool block_probe_table(const blk_caps_t *cands, uint32_t n, blk_caps_t *out)
{
    uint32_t lim;
    uint32_t i;
    if (!cands || !out || n == 0)
        return false;
    lim = n > 8u ? 8u : n;
    for (i = 0; i < lim; i++)
    {
        if (block_probe_slot(&cands[i], out))
            return true;
    }
    return false;
}

#endif /* BLOCK_PROBE_H */
