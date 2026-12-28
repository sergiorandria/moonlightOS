/*
 * softfloat_core.h - rounding mode, storage unions and declarations.
 *
 * Verbatim split from softfloat.c; included only by softfloat.c in
 * the libc single-TU build. Not standalone: shares IEEE-754 pack and
 * unpack helpers defined in earlier unity headers.
 */
#ifndef LIBC_SOFTFLOAT_CORE_H
#define LIBC_SOFTFLOAT_CORE_H

int __ml_fenv_round(void);

/* Forward declarations (helpers call across sections). */
double __adddf3(double a, double b);
double __subdf3(double a, double b);
double __muldf3(double a, double b);
double __divdf3(double a, double b);
double __floatdidf(long a);
double __floatundidf(unsigned long a);
double __floatunsidf(unsigned a);
double __extendsfdf2(float a);
float __truncdfsf2(double a);
long __fixdfdi(double a);
unsigned long __fixunsdfdi(double a);

#define FE_TONEAREST 0
#define FE_DOWNWARD 1
#define FE_UPWARD 2
#define FE_TOWARDZERO 3

typedef union {
    double d;
    uint64_t u;
} ml_du_t;

typedef union {
    float f;
    uint32_t u;
} ml_fu_t;

static int ml_mode(void) {
    int m = __ml_fenv_round();
    return m >= 0 && m <= 3 ? m : 0;
}

#endif /* LIBC_SOFTFLOAT_CORE_H */
