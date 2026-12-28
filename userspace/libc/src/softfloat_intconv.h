/*
 * softfloat_intconv.h - signed and unsigned integer to double conversions.
 *
 * Verbatim split from softfloat.c; included only by softfloat.c in
 * the libc single-TU build. Not standalone: shares IEEE-754 pack and
 * unpack helpers defined in earlier unity headers.
 */
#ifndef LIBC_SOFTFLOAT_INTCONV_H
#define LIBC_SOFTFLOAT_INTCONV_H

double __floatsidf(int a) { return __floatdidf((long)a); }

double __floatdidf(long a) {
    int sign = 0;
    uint64_t m;
    int exp = 63, mode = ml_mode();
    if (a == 0) return 0.0;
    if (a < 0) {
        sign = 1;
        m = (uint64_t)(-(a + 1)) + 1;
    } else {
        m = (uint64_t)a;
    }
    while ((m & (1ull << 63)) == 0) {
        m <<= 1;
        exp--;
    }
    /* m has 64 bits with top set: shift to 53+3 with sticky. */
    {
        uint64_t lo = m & ((1ull << 8) - 1);
        uint64_t mm = m >> 8;
        if (lo) mm |= 1;
        return (ml_du_t){
            .u = ml_pack_d(sign, exp - 11, (mm << 0), mode)}
            .d;
    }
}

double __floatunsidf(unsigned a) { return __floatundidf(a); }

double __floatundidf(unsigned long a) {
    uint64_t m = a;
    int exp = 63, mode = ml_mode();
    if (a == 0) return 0.0;
    while ((m & (1ull << 63)) == 0) {
        m <<= 1;
        exp--;
    }
    {
        uint64_t lo = m & ((1ull << 8) - 1);
        uint64_t mm = m >> 8;
        if (lo) mm |= 1;
        return (ml_du_t){.u = ml_pack_d(0, exp - 11, mm, mode)}.d;
    }
}

#endif /* LIBC_SOFTFLOAT_INTCONV_H */
