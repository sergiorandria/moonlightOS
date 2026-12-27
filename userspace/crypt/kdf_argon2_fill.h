/*
 * kdf_argon2_fill.h - block codec, BlaMka compression, addressing and slice fill.
 *
 * Verbatim split from kdf_production.h; included only by that header.
 * Not standalone: shares production constants and helpers defined in
 * earlier unity headers.
 */
#ifndef KDF_ARGON2_FILL_H
#define KDF_ARGON2_FILL_H

/* ---- 1024-byte block codec (u64[128] working form). ---- */

static inline void a2_block_load(const uint8_t *b, uint64_t v[128])
{
    unsigned i;
    for (i = 0; i < 128; i++) /* bound: 128 */
        v[i] = a2_ld64le(b + 8 * i);
}

static inline void a2_block_store(uint8_t *b, const uint64_t v[128])
{
    unsigned i;
    for (i = 0; i < 128; i++) /* bound: 128 */
        a2_st64le(b + 8 * i, v[i]);
}

/* One BlaMka column/row round over 16 words (reference BLAKE2_ROUND_NOMSG). */
static inline void a2_round16(uint64_t v[16])
{
    a2_nomsg_g(&v[0], &v[4], &v[8], &v[12]);
    a2_nomsg_g(&v[1], &v[5], &v[9], &v[13]);
    a2_nomsg_g(&v[2], &v[6], &v[10], &v[14]);
    a2_nomsg_g(&v[3], &v[7], &v[11], &v[15]);
    a2_nomsg_g(&v[0], &v[5], &v[10], &v[15]);
    a2_nomsg_g(&v[1], &v[6], &v[11], &v[12]);
    a2_nomsg_g(&v[2], &v[7], &v[8], &v[13]);
    a2_nomsg_g(&v[3], &v[4], &v[9], &v[14]);
}

/* Compression G: next = P(ref ^ prev) ^ (with_xor ? (ref ^ prev ^ next) : (ref ^ prev)).
 * next must be valid (read only when with_xor, always written). */
static inline void a2_fill_block(const uint8_t *prev, const uint8_t *ref,
                                 uint8_t *next, int with_xor)
{
    uint64_t r[128];
    uint64_t t[128];
    uint64_t w[128];
    uint64_t t16[16];
    unsigned i, j;
    a2_block_load(ref, r);
    a2_block_load(prev, t);
    for (i = 0; i < 128; i++) /* bound: 128 */
        r[i] ^= t[i];
    for (i = 0; i < 128; i++) /* bound: 128 */
        t[i] = r[i];
    if (with_xor) {
        a2_block_load(next, w);
        for (i = 0; i < 128; i++) /* bound: 128 */
            t[i] ^= w[i];
    }
    for (i = 0; i < 8; i++) { /* bound: 8 (row groups) */
        for (j = 0; j < 16; j++) /* bound: 16 */
            t16[j] = r[16 * i + j];
        a2_round16(t16);
        for (j = 0; j < 16; j++) /* bound: 16 */
            r[16 * i + j] = t16[j];
    }
    for (i = 0; i < 8; i++) { /* bound: 8 (column groups) */
        for (j = 0; j < 8; j++) { /* bound: 8 */
            t16[2 * j] = r[16 * j + 2 * i];
            t16[2 * j + 1] = r[16 * j + 2 * i + 1];
        }
        a2_round16(t16);
        for (j = 0; j < 8; j++) { /* bound: 8 */
            r[16 * j + 2 * i] = t16[2 * j];
            r[16 * j + 2 * i + 1] = t16[2 * j + 1];
        }
    }
    for (i = 0; i < 128; i++) /* bound: 128 */
        w[i] = t[i] ^ r[i];
    a2_block_store(next, w);
    crypt_wipe(r, sizeof(r));
    crypt_wipe(t, sizeof(t));
    crypt_wipe(w, sizeof(w));
    crypt_wipe(t16, sizeof(t16));
}

/* Index mapping (reference index_alpha, uint32 wrap preserved):
 * pseudo_rand in [0, reference_area_size). */
static inline uint32_t a2_index_alpha(uint32_t pass, uint32_t slice,
                                      uint32_t index, uint32_t lane_len,
                                      uint32_t seg_len, uint32_t pseudo_rand,
                                      int same_lane)
{
    uint32_t ref_area;
    uint64_t rp;
    uint32_t start = 0;
    if (pass == 0) {
        if (slice == 0) {
            ref_area = index - 1; /* all but the previous */
        } else if (same_lane) {
            ref_area = slice * seg_len + index - 1;
        } else {
            ref_area = slice * seg_len + ((index == 0) ? (uint32_t)-1 : 0);
        }
    } else {
        if (same_lane) {
            ref_area = lane_len - seg_len + index - 1;
        } else {
            ref_area = lane_len - seg_len + ((index == 0) ? (uint32_t)-1 : 0);
        }
    }
    rp = (uint64_t)pseudo_rand;
    rp = (rp * rp) >> 32;
    rp = (uint64_t)ref_area - 1 - (((uint64_t)ref_area * rp) >> 32);
    if (pass != 0)
        start = (slice == (uint32_t)(ARGON2_SYNC_POINTS - 1)) ? 0 : (slice + 1) * seg_len;
    return (uint32_t)((start + rp) % lane_len);
}

/* One slice fill (reference fill_segment, single-threaded order).
 * mem holds nblocks consecutive 1024-byte blocks. */
static inline void a2_fill_segment(uint8_t *mem, uint32_t pass, uint32_t lane,
                                   uint32_t slice, uint32_t lanes,
                                   uint32_t lane_len, uint32_t seg_len,
                                   uint32_t mem_blocks, uint32_t passes)
{
    uint8_t zblk[1024];
    uint8_t iblk[1024];
    uint8_t ablk[1024];
    uint32_t i, start;
    uint32_t curr, prev;
    unsigned k;
    /* Argon2id: data-independent addressing for the first half
     * (slices 0,1) of the first pass; data-dependent otherwise. */
    int dia = (pass == 0 && slice < (uint32_t)(ARGON2_SYNC_POINTS / 2));
    for (k = 0; k < 1024; k++) { /* bound: 1024 */
        zblk[k] = 0;
        iblk[k] = 0;
        ablk[k] = 0;
    }
    if (dia) {
        a2_st64le(iblk, (uint64_t)pass);
        a2_st64le(iblk + 8, (uint64_t)lane);
        a2_st64le(iblk + 16, (uint64_t)slice);
        a2_st64le(iblk + 24, (uint64_t)mem_blocks);
        a2_st64le(iblk + 32, (uint64_t)passes);
        a2_st64le(iblk + 40, (uint64_t)ARGON2_TYPE_ID);
    }
    start = 0;
    if (pass == 0 && slice == 0) {
        start = 2; /* first two blocks are the H' seeds, already placed */
        if (dia) {
            /* First address block (reference next_addresses). */
            uint64_t ctr = a2_ld64le(iblk + 48) + 1;
            a2_st64le(iblk + 48, ctr);
            a2_fill_block(zblk, iblk, ablk, 0);
            a2_fill_block(zblk, ablk, ablk, 0);
        }
    }
    curr = lane * lane_len + slice * seg_len + start;
    if (curr % lane_len == 0)
        prev = curr + lane_len - 1; /* last block in this lane */
    else
        prev = curr - 1;
    for (i = start; i < seg_len; i++) { /* bound: seg_len */
        uint64_t pseudo;
        uint32_t ref_lane, ref_index;
        if (curr % lane_len == 1)
            prev = curr - 1;
        if (dia) {
            if (i % (uint32_t)ARGON2_ADDRESSES_IN_BLOCK == 0) {
                uint64_t ctr = a2_ld64le(iblk + 48) + 1;
                a2_st64le(iblk + 48, ctr);
                a2_fill_block(zblk, iblk, ablk, 0);
                a2_fill_block(zblk, ablk, ablk, 0);
            }
            pseudo = a2_ld64le(ablk + 8 * (i % (uint32_t)ARGON2_ADDRESSES_IN_BLOCK));
        } else {
            pseudo = a2_ld64le(mem + (unsigned long)prev * 1024UL);
        }
        ref_lane = (uint32_t)(pseudo >> 32) % lanes;
        if (pass == 0 && slice == 0)
            ref_lane = lane; /* cannot reference other lanes yet */
        ref_index = a2_index_alpha(pass, slice, i, lane_len, seg_len,
                                   (uint32_t)(pseudo & 0xffffffffULL),
                                   ref_lane == lane);
        a2_fill_block(mem + (unsigned long)prev * 1024UL,
                      mem + ((unsigned long)ref_lane * lane_len + ref_index) * 1024UL,
                      mem + (unsigned long)curr * 1024UL,
                      pass != 0);
        curr++;
        prev++;
    }
    crypt_wipe(zblk, sizeof(zblk));
    crypt_wipe(iblk, sizeof(iblk));
    crypt_wipe(ablk, sizeof(ablk));
}

/* Aligned block count (reference argon2.c sizing): memory is truncated to
 * lanes*4 blocks, minimum 8 blocks per lane. Returns 0 ok, -1 bad args. */
static inline int argon2id_blocks(unsigned long memory_kb,
                                  unsigned long parallelism,
                                  unsigned long *nblocks)
{
    unsigned long long seg;
    if (!nblocks)
        return -1;
    if (parallelism < 1 || parallelism > 64)
        return -1;
    if (memory_kb < 8UL * parallelism)
        return -1;
    if (memory_kb > 0xffffffffUL)
        return -1;
    seg = (unsigned long long)memory_kb / ((unsigned long long)parallelism * 4ULL);
    if (seg == 0)
        return -1;
    *nblocks = (unsigned long)(seg * (unsigned long long)parallelism * 4ULL);
    return 0;
}

#endif /* KDF_ARGON2_FILL_H */
