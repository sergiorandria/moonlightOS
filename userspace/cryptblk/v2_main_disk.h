/*
 * v2_main_disk.h - persistent disk-region cache and T_KEY consumer.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * cryptblk single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_DISK_H
#define V2_MAIN_DISK_H

/* ---- Persistent region (CR_FILE_DISK): word-granular, one-sector cache.
 *
 * The shell persists its filesystem image here. Words are 8 bytes (the IPC
 * argument width), so a 4 KiB sector holds 512 of them; without the cache
 * every word would cost a decrypt + re-seal of the whole sector. The cache
 * is flushed on sector change, on any op that reuses st->io, and on an
 * explicit DSYNC, so a run of ascending writes touches each sector once. */

static long disk_flush(crypt_state_t *st)
{
    if (!st)
        return -1;
    if (!st->cache_dirty)
        return 0;
    if (!st->vmk_valid || !st->cache_valid)
        return CR_LOCKED;
    if (sec_write(st, st->cache_sec, st->io) != 0)
        return -1;
    st->cache_dirty = 0;
    return 0;
}

static void disk_drop(crypt_state_t *st)
{
    if (!st)
        return;
    st->cache_valid = 0;
    st->cache_dirty = 0;
    st->cache_sec = 0;
}

/* Bring the sector holding word `wo` of the persistent region into st->io. */
static long disk_load(crypt_state_t *st, unsigned long wo)
{
    unsigned long s;
    if (!st || !st->vmk_valid || st->nfiles != 3)
        return CR_LOCKED;
    if (wo >= CR_DISK_LEN * 512UL)
        return CR_NOTFOUND;
    s = (unsigned long)st->files[2].start + wo / 512UL;
    if (st->cache_valid && st->cache_sec == s)
        return 0;
    if (disk_flush(st) != 0) {
        disk_drop(st);
        return -1;
    }
    if (sec_read(st, s, st->io) != 0) {
        disk_drop(st);
        return -1;
    }
    st->cache_sec = s;
    st->cache_valid = 1;
    st->cache_dirty = 0;
    return 0;
}

static long disk_get(crypt_state_t *st, unsigned long wo, uint64_t *out)
{
    unsigned long k, base;
    uint64_t w = 0;
    long r;
    if (!out)
        return -1;
    r = disk_load(st, wo);
    if (r != 0)
        return r;
    base = (wo % 512UL) * 8UL;
    for (k = 0; k < 8UL; k++) /* bound: 8 */
        w |= (uint64_t)st->io[base + k] << (8u * k);
    *out = w;
    return 0;
}

static long disk_put(crypt_state_t *st, unsigned long wo, uint64_t v)
{
    unsigned long k, base;
    long r = disk_load(st, wo);
    if (r != 0)
        return r;
    base = (wo % 512UL) * 8UL;
    for (k = 0; k < 8UL; k++) /* bound: 8 */
        st->io[base + k] = (uint8_t)(v >> (8u * k));
    st->cache_dirty = 1;
    return 0;
}

/* T_KEY consumer: MAP the granted frame at CRYPT_KEY_SLOT, READ the 4 VMK
 * words, canary-verify the key, ack, UNMAP. The vault owns the frame
 * lifecycle (it wipes + REVOKEs after our ack): revoking here would drop
 * the vault's caps before its wipe and leak VMK bytes into a freed
 * frame, so this side NEVER revokes.
 *
 * GREP-GATE BOUNDARY (Task 6): this function contains no u_puts/u_putc
 * calls. The ack carries (tag, slot) only, and every failure path wipes.
 */
static long key_consume(crypt_state_t *st, unsigned long slot)
{
    unsigned long i;
    if (!st || slot >= 8UL)
        return -1;
    if (u_invoke(V2_INV_MAP, CRYPT_KEY_SLOT,
                 (long)CRYPT_SCRATCH_VPN, 0) != 0)
        return -1; /* no granted frame behind the notice: silent drop */
    for (i = 0; i < 4UL; i++) { /* bound: 4 (VMK words) */
        if (u_invoke(V2_INV_READ, (long)CRYPT_SCRATCH_VPN,
                     (long)(st->vmk + i * 8UL), 0) != 0) {
            crypt_wipe(st->vmk, sizeof(st->vmk));
            u_invoke(V2_INV_UNMAP, (long)CRYPT_SCRATCH_VPN, 0, 0);
            return -1;
        }
    }
    u_invoke(V2_INV_UNMAP, (long)CRYPT_SCRATCH_VPN, 0, 0);
    /* Canary-verify the received key before trusting it. */
    st->vmk_valid = 1;
    if (sec_read(st, CR_CANARY_SEC, st->io) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        return -1;
    }
    for (i = 0; i < 4096; i++) { /* bound: 4096 */
        if (st->io[i] != canary_byte(i)) {
            crypt_wipe(st->vmk, sizeof(st->vmk));
            crypt_wipe(st->io, CR_IO_SZ);
            st->vmk_valid = 0;
            return -1;
        }
    }
    crypt_wipe(st->io, CR_IO_SZ);
    {
        uint64_t ack[4];
        ack[0] = (uint64_t)T_KEY_ACK;
        ack[1] = (uint64_t)slot;
        ack[2] = 0;
        ack[3] = 0;
        /* Cross-qube ack: needs our QX (boot grant, kernel/kboot.c). A
         * failed SEND fails closed with the VMK wiped: an unacked vault
         * wipes + revokes on its own expiry. */
        if (u_send(8, ack, 4) != 0) {
            crypt_wipe(st->vmk, sizeof(st->vmk));
            st->vmk_valid = 0;
            return -1;
        }
    }
    return 0;
}

#endif /* V2_MAIN_DISK_H */
