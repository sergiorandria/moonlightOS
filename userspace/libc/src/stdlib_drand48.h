/*
 * stdlib_drand48.h - drand48 family of 48-bit LCG functions.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_DRAND48_H
#define LIBC_STDLIB_DRAND48_H

/* ---- drand48 family (48-bit LCG, IEEE 754 doubles) ---- */

static unsigned short ml_drand48_x[3] = {0x1234, 0xABCD, 0x330E};
static unsigned short ml_drand48_a[3] = {0xE66D, 0xDEEC, 0x0005};
static unsigned short ml_drand48_c = 0x000B;

static void ml_drand48_step(void) {
    unsigned long acc;
    acc = (unsigned long)ml_drand48_a[0] * ml_drand48_x[0] + ml_drand48_c;
    ml_drand48_x[0] = (unsigned short)(acc & 0xFFFF);
    acc >>= 16;
    acc += (unsigned long)ml_drand48_a[0] * ml_drand48_x[1] +
           (unsigned long)ml_drand48_a[1] * ml_drand48_x[0];
    ml_drand48_x[1] = (unsigned short)(acc & 0xFFFF);
    acc >>= 16;
    acc += (unsigned long)ml_drand48_a[0] * ml_drand48_x[2] +
           (unsigned long)ml_drand48_a[1] * ml_drand48_x[1] +
           (unsigned long)ml_drand48_a[2] * ml_drand48_x[0];
    ml_drand48_x[2] = (unsigned short)(acc & 0xFFFF);
}

static double ml_drand48_out(const unsigned short x[3]) {
    return ((double)x[0] / 281474976710656.0) +
           ((double)x[1] / 4294967296.0) +
           ((double)x[2] / 65536.0);
}

double drand48(void) {
    ml_drand48_step();
    return ml_drand48_out(ml_drand48_x);
}

double erand48(unsigned short x[3]) {
    unsigned short save[3];
    double r;
    memcpy(save, ml_drand48_x, sizeof(save));
    memcpy(ml_drand48_x, x, sizeof(save));
    ml_drand48_step();
    r = ml_drand48_out(ml_drand48_x);
    memcpy(x, ml_drand48_x, sizeof(save));
    memcpy(ml_drand48_x, save, sizeof(save));
    return r;
}

long lrand48(void) {
    ml_drand48_step();
    return (long)(((unsigned long)ml_drand48_x[2] << 15) |
                  ((unsigned long)ml_drand48_x[1] >> 1));
}

long nrand48(unsigned short x[3]) {
    unsigned short save[3];
    long r;
    memcpy(save, ml_drand48_x, sizeof(save));
    memcpy(ml_drand48_x, x, sizeof(save));
    ml_drand48_step();
    r = (long)(((unsigned long)ml_drand48_x[2] << 15) |
               ((unsigned long)ml_drand48_x[1] >> 1));
    memcpy(x, ml_drand48_x, sizeof(save));
    memcpy(ml_drand48_x, save, sizeof(save));
    return r;
}

long mrand48(void) {
    int32_t v;
    ml_drand48_step();
    /* High 32 bits of the 48-bit state, reinterpreted signed. */
    v = (int32_t)(((uint32_t)ml_drand48_x[2] << 16) | ml_drand48_x[1]);
    return (long)v;
}

long jrand48(unsigned short x[3]) {
    unsigned short save[3];
    int32_t v;
    long r;
    memcpy(save, ml_drand48_x, sizeof(save));
    memcpy(ml_drand48_x, x, sizeof(save));
    ml_drand48_step();
    v = (int32_t)(((uint32_t)ml_drand48_x[2] << 16) | ml_drand48_x[1]);
    r = (long)v;
    memcpy(x, ml_drand48_x, sizeof(save));
    memcpy(ml_drand48_x, save, sizeof(save));
    return r;
}

void srand48(long seed) {
    ml_drand48_x[0] = 0x330E;
    ml_drand48_x[1] = (unsigned short)(seed & 0xFFFF);
    ml_drand48_x[2] = (unsigned short)((seed >> 16) & 0xFFFF);
    ml_drand48_a[0] = 0xE66D;
    ml_drand48_a[1] = 0xDEEC;
    ml_drand48_a[2] = 0x0005;
    ml_drand48_c = 0x000B;
}

unsigned short *seed48(unsigned short seed[3]) {
    static unsigned short prev[3];
    memcpy(prev, ml_drand48_x, sizeof(prev));
    if (seed) memcpy(ml_drand48_x, seed, sizeof(prev));
    ml_drand48_a[0] = 0xE66D;
    ml_drand48_a[1] = 0xDEEC;
    ml_drand48_a[2] = 0x0005;
    ml_drand48_c = 0x000B;
    return prev;
}

void lcong48(unsigned short param[7]) {
    int i;
    for (i = 0; i < 3; i++) ml_drand48_x[i] = param[i];
    for (i = 0; i < 3; i++) ml_drand48_a[i] = param[i + 3];
    ml_drand48_c = param[6];
}


#endif /* LIBC_STDLIB_DRAND48_H */
