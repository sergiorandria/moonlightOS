/*
 * crypt_des.h - setkey and encrypt DES operations.
 *
 * Verbatim split from crypt.c; included only by crypt.c in the libc
 * single-TU build. Not standalone: shares digest cores, tables and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_CRYPT_DES_H
#define LIBC_CRYPT_DES_H

void setkey(const char *key) {
    int i;
    uint64_t k = 0;
    if (!key) {
        ml_des_havekey = 0;
        return;
    }
    for (i = 0; i < 64 && key[i]; i++) {
        k <<= 1;
        if (key[i] == '1') k |= 1;
    }
    k <<= (64 - i);
    ml_des_keybits = k;
    ml_des_havekey = 1;
}

static uint64_t ml_des_perm(uint64_t in, const unsigned char *tab, int n) {
    uint64_t out = 0;
    int i;
    for (i = 0; i < n; i++) {
        out <<= 1;
        out |= (in >> (64 - tab[i])) & 1;
    }
    return out << (64 - n);
}

static void ml_des_keys(uint64_t sub[16]) {
    uint32_t c = 0, d = 0;
    int i, r;
    for (i = 0; i < 28; i++) {
        c <<= 1;
        c |= (uint32_t)((ml_des_keybits >> (64 - ml_des_pc1[i])) & 1);
    }
    for (i = 28; i < 56; i++) {
        d <<= 1;
        d |= (uint32_t)((ml_des_keybits >> (64 - ml_des_pc1[i])) & 1);
    }
    for (r = 0; r < 16; r++) {
        uint64_t cd;
        uint64_t k = 0;
        c = ((c << ml_des_rot[r]) | (c >> (28 - ml_des_rot[r]))) & 0xFFFFFFF;
        d = ((d << ml_des_rot[r]) | (d >> (28 - ml_des_rot[r]))) & 0xFFFFFFF;
        /* CD is 56 bits wide: C in [63..36], D in [35..8], so PC2
         * (1-relative, MSB-first) indexes it directly. */
        cd = ((uint64_t)c << 36) | ((uint64_t)d << 8);
        for (i = 0; i < 48; i++) {
            k <<= 1;
            k |= (cd >> (64 - ml_des_pc2[i])) & 1;
        }
        sub[r] = k << 16;
    }
}

static uint32_t ml_des_f(uint32_t r, uint64_t sub) {
    uint64_t e = 0;
    uint32_t out = 0;
    int i;
    for (i = 0; i < 48; i++) {
        e <<= 1;
        e |= (r >> (32 - ml_des_e[i])) & 1;
    }
    e ^= sub >> 16;
    for (i = 0; i < 8; i++) {
        unsigned row, col;
        unsigned v = (unsigned)((e >> (42 - i * 6)) & 0x3F);
        row = ((v >> 4) & 2) | (v & 1);
        col = (v >> 1) & 15;
        out = (out << 4) | ml_des_s[i][row * 16 + col];
    }
    {
        uint32_t p = 0;
        for (i = 0; i < 32; i++) {
            p <<= 1;
            p |= (out >> (32 - ml_des_p[i])) & 1;
        }
        return p;
    }
}

void encrypt(char *block, int edflag) {
    uint64_t sub[16], data = 0, ip;
    uint32_t l, r, t;
    int i, round;
    if (!block || !ml_des_havekey) return;
    for (i = 0; i < 64 && block[i]; i++) {
        data <<= 1;
        if (block[i] == '1') data |= 1;
    }
    data <<= (64 - i);
    ml_des_keys(sub);
    ip = ml_des_perm(data, ml_des_ip, 64);
    l = (uint32_t)(ip >> 32);
    r = (uint32_t)ip;
    for (round = 0; round < 16; round++) {
        int k = edflag ? 15 - round : round;
        t = r;
        r = l ^ ml_des_f(r, sub[k]);
        l = t;
    }
    {
        uint64_t pre = ((uint64_t)r << 32) | l;
        uint64_t fp = ml_des_perm(pre, ml_des_fp, 64);
        for (i = 63; i >= 0; i--) {
            block[i] = (fp & 1) ? '1' : '0';
            fp >>= 1;
        }
    }
}

#endif /* LIBC_CRYPT_DES_H */
