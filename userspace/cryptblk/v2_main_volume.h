/*
 * v2_main_volume.h - device bring-up, vault-seeded unlock/format and superblock.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * cryptblk single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_VOLUME_H
#define V2_MAIN_VOLUME_H

/* ---- Driver bring-up (S3-net pattern, single queue). ---- */

/* Bring-up: probe, 2 DMA frames, capacity. Runs once at boot; any failure
 * parks fail-closed (silent: the missing CRYPT: markers fail the gate). On
 * success st->regs/capacity are live and both DMA frames stay mapped for the
 * ELF lifetime (steady +2 frames).
 *
 * R1.4: the kernel owns the device. The transport leaf is READ-ONLY
 * (kernel/dev_wire.c dev_leaf_readonly_owner), so this driver performs NO
 * STATUS/feature/queue writes; the kernel negotiates the modern transport and
 * sets up queue 0 on the first V2_INV_DMA_SUBMIT, from its own records. Here
 * we only map the two frames, zero them, and read the device config. */
static void blk_bringup(crypt_state_t *st)
{
    volatile uint32_t *regs = blk_find();
    uint8_t *qf;
    uint8_t *df;
    unsigned long i;
    uint64_t cap_lo, cap_hi;

    if (!regs)
        blk_no_disk();
    st->regs = regs;

    /* Two DMA frames (RW only): Q holds desc[16]/avail/used + the 16B
     * request header + status byte; D holds one 512B data staging slot. */
    st->slot_q = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    st->slot_d = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    if (st->slot_q < 0 || st->slot_d < 0 ||
        u_invoke(V2_INV_MAP, st->slot_q, CRYPT_DMA_Q_VPN, 0) != 0 ||
        u_invoke(V2_INV_MAP, st->slot_d, CRYPT_DMA_D_VPN, 0) != 0)
        blk_no_disk();

    /* Zero both pages, then lay out the queue: desc[16] @0, avail @256,
     * used @512 (16 ring entries), request header @1024, status @1040. We own
     * only the ring FLAGS (the descriptor chain + available entries + avail
     * idx are the kernel's, written by V2_INV_DMA_SUBMIT). */
    qf = (uint8_t *)CRYPT_DMA_Q_VA;
    df = (uint8_t *)CRYPT_DMA_D_VA;
    for (i = 0; i < 4096; i++) { /* bound: 4096 */
        qf[i] = 0;
        df[i] = 0;
    }
    *(uint16_t *)(qf + 256) = 0; /* avail.flags */
    *(uint16_t *)(qf + 512) = 0; /* used.flags */
    blk_fence();

    /* Capacity: u64 LE 512B-sector count at config+0 (two u32 reads). */
    cap_lo = (uint64_t)blk_r(regs, BLK_R_CONFIG);
    cap_hi = (uint64_t)blk_r(regs, BLK_R_CONFIG + 4u);
    st->capacity = cap_lo | (cap_hi << 32);
    if (st->capacity < 524288UL)
        blk_no_disk(); /* not the 256M smoke disk: fail closed */
    st->expect_used = 0;
}

/* ---- Vault-seeded unlock + format (see file header). ---- */

/* Long-term volume password: the KEK that must SURVIVE REBOOTS. The vault
 * seed is fresh on every boot (R3.1), so a seed-derived KEK can never
 * unwrap a volume written by a previous boot — which is why the boot demo
 * used to reformat on every start and no disk could persist. The volume
 * slot is therefore wrapped under this fixed development passphrase
 * (PBKDF2, per-volume salt and per-slot iters in the header). The vault
 * seed still seeds the DRBG so format-time material stays fresh.
 *
 * SECURITY NOTE: a compiled-in passphrase means an attacker holding the
 * disk image can mount it offline. That is the documented dev trade-off
 * for persistence; production replaces this with a user-entered unlock
 * (or a vault-held long-term KEK) without changing the on-disk format. */
#define CRYPT_BOOT_PASS "moonlightOS-dev-volume-key"

static void crypt_boot_pass(uint8_t pw[32])
{
    static const char k[] = CRYPT_BOOT_PASS;
    unsigned long i;
    unsigned long n = sizeof(k) - 1UL;
    for (i = 0; i < 32UL; i++) /* bound: 32 (KEK password bytes) */
        pw[i] = (uint8_t)k[i % n];
}

static uint8_t probe_byte(unsigned long o)
{
    return (uint8_t)(0xA5u ^ (o & 0xFFu) ^ ((o >> 8) & 0xFFu));
}

static uint8_t canary_byte(unsigned long o)
{
    return (uint8_t)(0xC0u ^ (o & 0xFFu) ^ ((o >> 8) & 0xFFu));
}

/* Derive the KEK: PBKDF2(volume password, header salt, slot-0 iters).
 * The slot work factor is authoritative (format and unlock agree through
 * it). The password is the boot passphrase above, not the per-boot vault
 * seed, so the volume stays unlockable across reboots. Wipes the derived
 * KEK on KDF failure. */
static int crypt_kek(const vol_header_t *h, const uint8_t *seed,
                     uint8_t kek[32])
{
    if (!h || !seed || !kek)
        return -1;
    if (h->slots[0].iters == 0)
        return -1;
    if (pbkdf2_hmac_sha256(seed, 32, h->salt,
                           32, h->slots[0].iters, kek, 32) != 0) {
        crypt_wipe(kek, 32);
        return -1;
    }
    return 0;
}

/* KEK under the reboot-stable volume password (see crypt_boot_pass).
 * Both format and unlock go through this, so the wrap password and the
 * unwrap password can never diverge. */
static int crypt_kek_volume(const vol_header_t *h, uint8_t kek[32])
{
    uint8_t pw[32];
    int r;
    if (!h || !kek)
        return -1;
    crypt_boot_pass(pw);
    r = crypt_kek(h, pw, kek);
    crypt_wipe(pw, sizeof(pw));
    return r;
}

/* Superblock entry stride/codec (entry = dirent[32] || owner u32 ||
 * start u64 || len u64, stride 64). */
#define CR_SB_ENT0 12UL
#define CR_SB_ENT1 76UL
#define CR_SB_ENT2 140UL

static int super_entry_build(uint8_t *b, unsigned long at, const uint8_t *nm,
                             unsigned long nmlen, uint32_t ino, uint32_t owner,
                             uint64_t start, uint64_t len)
{
    layout_dirent_t d;
    unsigned long i;
    if (!b || !nm)
        return -1;
    if (layout_dirent_set(&d, nm, nmlen, ino) != 0)
        return -1;
    if (layout_dirent_encode(&d, b + at, 32) != 0)
        return -1;
    blk_st32le(b + at + 32, owner);
    for (i = 0; i < 4; i++) /* bound: 4 (pad) */
        b[at + 36 + i] = 0;
    blk_st64le(b + at + 40, start);
    blk_st64le(b + at + 48, len);
    return 0;
}

static int super_entry_parse(const uint8_t *b, unsigned long at,
                             uint32_t want_ino, uint32_t want_owner,
                             crypt_fent_t *out)
{
    layout_dirent_t d;
    unsigned long i;
    uint32_t owner;
    uint64_t start, len;
    if (!b || !out)
        return -1;
    if (layout_dirent_decode(b + at, 32, &d) != 0)
        return -1;
    if (d.ino != want_ino)
        return -1;
    owner = layout_ld32le(b + at + 32);
    if (owner != want_owner)
        return -1;
    for (i = 0; i < 4; i++) /* bound: 4 (pad must be zero) */
        if (b[at + 36 + i] != 0)
            return -1;
    start = layout_ld64le(b + at + 40);
    len = layout_ld64le(b + at + 48);
    out->dent = d;
    out->owner = owner;
    out->start = start;
    out->len = len;
    return 0;
}

/* Format-if-absent core (header + canary + superblock + probe extent).
 * Leaves the VMK wiped and vmk_valid CLEAR so the unlock step re-derives
 * uniformly on both the format and volume-ok paths (the locked leg runs
 * on live state either way). Returns 0 ok, -1 fail-closed. */
static int crypt_format(crypt_state_t *st, const uint8_t *seed)
{
    uint8_t kek[32];
    uint8_t salt8[8];
    uint8_t mix[40];
    uint64_t now;
    vol_header_t *h;
    unsigned long i;
    unsigned long start = 0;
    unsigned long dstart = 0;
    uint8_t nm_probe[5];
    uint8_t nm_blk0[4];
    uint8_t nm_disk[4];
    if (!st)
        return -1;
    if (!seed)
        return -1;
    h = &st->hdr;
    crypt_wipe(h, sizeof(*h));
    h->magic = CRYPT_MAGIC;
    h->version = CRYPT_VERSION;
    h->nslots = 1;
    h->iters = (uint32_t)CRYPT_KDF_SMOKE_ITERS;
    h->reserved = 0;
    h->slots[0].iters = (uint32_t)CRYPT_KDF_SMOKE_ITERS;
    h->slots[0].label = CRYPT_QUBE;
    /* Fresh per-format DRBG state (no fixed seed): the caller seed
     * folded with rdtime reseeds the production DRBG; the header salt, VMK
     * and slot salt come from fresh drbg_generate_production bytes. The
     * salt is stored in the header, so freshness here never affects
     * unlock stability across boots. Entropy claim is conservative (64):
     * the vault-attested words are near-public (see seed-honesty note),
     * so only rdtime + transport timing back the estimate; pulls per
     * boot (≈4) sit orders of magnitude below the catastrophic gate. */
    now = u_rdtime();
    for (i = 0; i < 8UL; i++) /* bound: 8 (rdtime bytes) */
        mix[i] = (uint8_t)(now >> (8u * i));
    for (i = 0; i < 32UL; i++) /* bound: 32 (seed bytes) */
        mix[8u + i] = seed[i];
    if (drbg_reseed_production(mix, sizeof(mix), 64) != 0) {
        crypt_wipe(mix, sizeof(mix));
        return -1;
    }
    crypt_wipe(mix, sizeof(mix));
    if (drbg_generate_production(h->salt, 32) != 0 ||
        drbg_generate_production(st->vmk, 32) != 0 ||
        drbg_generate_production(salt8, 8) != 0) {
        crypt_wipe(h->salt, sizeof(h->salt));
        crypt_wipe(st->vmk, sizeof(st->vmk));
        crypt_wipe(salt8, sizeof(salt8));
        return -1;
    }
    if (crypt_kek_volume(h, kek) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        return -1;
    }
    if (slot_wrap(kek, st->vmk, salt8, CRYPT_QUBE,
                   (uint32_t)CRYPT_KDF_SMOKE_ITERS, &h->slots[0]) != 0) {
        crypt_wipe(kek, sizeof(kek));
        crypt_wipe(salt8, sizeof(salt8));
        crypt_wipe(st->vmk, sizeof(st->vmk));
        slot_wipe(&h->slots[0]);
        return -1;
    }
    crypt_wipe(kek, sizeof(kek));
    crypt_wipe(salt8, sizeof(salt8));
    /* Header is plaintext metadata: raw writes, no VMK needed. USED
     * bytes (568) all fit in sector 0; sector 1 is zero/reserved. */
    if (layout_encode(h, st->io, 4096) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        return -1;
    }
    if (blk4k_write(st, 0, st->io) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        crypt_wipe(st->io, CR_IO_SZ);
        return -1;
    }
    for (i = 0; i < 4096; i++) /* bound: 4096 */
        st->io[i] = 0;
    if (blk4k_write(st, 1, st->io) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        return -1;
    }
    /* AEAD sectors need the VMK live briefly; it is wiped below. */
    st->vmk_valid = 1;
    for (i = 0; i < 4096; i++) /* bound: 4096 */
        st->io[i] = canary_byte(i);
    if (sec_write(st, CR_CANARY_SEC, st->io) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        return -1;
    }
    /* Probe extent: first-fit from the empty arena (deterministic). */
    if (layout_alloc_init(&st->arena, CR_ARENA_BASE, CR_ARENA_LEN) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        return -1;
    }
    if (layout_alloc(&st->arena, 1, &start) != 0 || start != CR_ARENA_BASE) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        return -1;
    }
    /* Persistent region: next first-fit run in the arena (deterministic). */
    if (layout_alloc(&st->arena, CR_DISK_LEN, &dstart) != 0 ||
        dstart != CR_ARENA_BASE + 1UL) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        return -1;
    }
    /* Seal the persistent region: a sector that was never written has no
     * tag, so its first read would fail AEAD. Zero + seal every sector now
     * and the region is readable (and blank) from the first boot on. st->io
     * is all zeros here, and it is rebuilt below for the superblock. */
    for (i = 0; i < 4096; i++) /* bound: 4096 */
        st->io[i] = 0;
    {
        unsigned long s;
        for (s = 0; s < CR_DISK_LEN; s++) { /* bound: CR_DISK_LEN */
            if (sec_write(st, dstart + s, st->io) != 0) {
                crypt_wipe(st->vmk, sizeof(st->vmk));
                st->vmk_valid = 0;
                return -1;
            }
        }
    }
    for (i = 0; i < 4096; i++) /* bound: 4096 */
        st->io[i] = 0;
    blk_st64le(st->io, CR_SUPER_MAGIC);
    blk_st32le(st->io + 8, (uint32_t)CR_SUPER_NFILES);
    nm_probe[0] = 112; nm_probe[1] = 114; nm_probe[2] = 111; /* "probe" */
    nm_probe[3] = 98; nm_probe[4] = 101;
    nm_blk0[0] = 98; nm_blk0[1] = 108; nm_blk0[2] = 107; nm_blk0[3] = 48; /* "blk0" */
    nm_disk[0] = 100; nm_disk[1] = 105; nm_disk[2] = 115; nm_disk[3] = 107; /* "disk" */
    if (super_entry_build(st->io, CR_SB_ENT0, nm_probe, 5, 1,
                          CRYPT_QUBE, (uint64_t)start, 1) != 0 ||
        super_entry_build(st->io, CR_SB_ENT1, nm_blk0, 4, 2,
                          CR_OWNER_ANY, 0, 0) != 0 ||
        super_entry_build(st->io, CR_SB_ENT2, nm_disk, 4, 3,
                          CR_OWNER_ANY, (uint64_t)dstart,
                          (uint64_t)CR_DISK_LEN) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        return -1;
    }
    if (sec_write(st, CR_SUPER_SEC, st->io) != 0) {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        return -1;
    }
    /* Back to locked: the unlock step re-derives through the real
     * KDF+unwrap+canary path on both boot paths. */
    crypt_wipe(st->vmk, sizeof(st->vmk));
    crypt_wipe(st->io, CR_IO_SZ);
    st->vmk_valid = 0;
    return 0;
}

/* Unlock: volume-password KEK -> unwrap slot 0 (label-pinned to this
 * qube) -> VMK -> canary-verify. Must start locked. `seed` is only the
 * caller's wipe-ownership token here (the KEK no longer derives from it).
 * Returns 0 ok, -1 fail-closed. */
static int crypt_unlock(crypt_state_t *st, const uint8_t *seed)
{
    uint8_t kek[32];
    unsigned long i;
    if (!st || !seed || st->vmk_valid || !st->hdr_valid)
        return -1;
    if (st->hdr.slots[0].label != (uint32_t)CRYPT_QUBE)
        return -1; /* volume slot is released to the cryptblk label only */
    if (crypt_kek_volume(&st->hdr, kek) != 0)
        return -1;
    if (slot_unwrap(kek, &st->hdr.slots[0], st->vmk) != 0) {
        crypt_wipe(kek, sizeof(kek));
        crypt_wipe(st->vmk, sizeof(st->vmk));
        return -1;
    }
    crypt_wipe(kek, sizeof(kek));
    st->vmk_valid = 1;
    /* Canary-verified key: the canary sector must open AND match. */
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
    return 0;
}

/* Load the mounted superblock post-unlock: parse entries, rebuild the
 * arena, and pin first-fit determinism (re-alloc must land on the
 * recorded probe extent). Returns 0 ok, -1 fail-closed. */
static int super_load(crypt_state_t *st)
{
    unsigned long start = 0;
    if (!st || !st->vmk_valid)
        return -1;
    if (sec_read(st, CR_SUPER_SEC, st->io) != 0)
        return -1;
    if (layout_ld64le(st->io) != CR_SUPER_MAGIC)
        return -1;
    if (layout_ld32le(st->io + 8) != (uint32_t)CR_SUPER_NFILES)
        return -1;
    if (super_entry_parse(st->io, CR_SB_ENT0, 1, (uint32_t)CRYPT_QUBE,
                          &st->files[0]) != 0)
        return -1;
    if (super_entry_parse(st->io, CR_SB_ENT1, 2, (uint32_t)CR_OWNER_ANY,
                          &st->files[1]) != 0)
        return -1;
    if (super_entry_parse(st->io, CR_SB_ENT2, 3, (uint32_t)CR_OWNER_ANY,
                          &st->files[2]) != 0)
        return -1;
    if (st->files[0].len != 1 ||
        st->files[0].start < CR_ARENA_BASE ||
        st->files[0].start >= CR_ARENA_BASE + CR_ARENA_LEN)
        return -1;
    if (st->files[1].len != 0 || st->files[1].start != 0)
        return -1;
    if (st->files[2].len != CR_DISK_LEN ||
        st->files[2].start < CR_ARENA_BASE ||
        st->files[2].start + CR_DISK_LEN > CR_ARENA_BASE + CR_ARENA_LEN)
        return -1;
    st->nfiles = 3;
    if (layout_alloc_init(&st->arena, CR_ARENA_BASE, CR_ARENA_LEN) != 0)
        return -1;
    if (layout_alloc(&st->arena, (unsigned long)st->files[0].len, &start) != 0)
        return -1;
    if (start != (unsigned long)st->files[0].start)
        return -1; /* first-fit must reproduce the recorded extent */
    if (layout_alloc(&st->arena, CR_DISK_LEN, &start) != 0)
        return -1;
    if (start != (unsigned long)st->files[2].start)
        return -1; /* persistent region extent must reproduce too */
    crypt_wipe(st->io, CR_IO_SZ);
    return 0;
}

#endif /* V2_MAIN_VOLUME_H */
