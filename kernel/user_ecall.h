/*
 * user_ecall.h - raw ecall wrappers and immediate-only print helpers.
 *
 * Verbatim split from user.c; included only by user.c as the single
 * kernel translation unit. Not standalone: shares file-scope
 * helpers and stack symbols defined earlier in the TU.
 */
#ifndef USER_ECALL_H
#define USER_ECALL_H

static long u_ecall3(long sys, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2) : "r"(r_a7) : "memory");
    return r_a0;
}

static long u_ecall4(long sys, long a0, long a1, long a2, long a3)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3) : "r"(r_a7) : "memory");
    return r_a0;
}

static void uputc(char c)
{
    u_ecall3(V2_PUTC, (long)(unsigned char)c, 0, 0);
}

static void upark(void)
{
    u_ecall3(V2_PARK, 0, 0, 0);
    for (;;)
        u_ecall3(V2_YIELD, 0, 0, 0); /* unreachable: park never returns */
}

static long usend(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_SEND, (long)ep, (long)p, (long)n);
}

/* RECV returns words-written in a0, kernel-stamped sender in a1,
 * sender qube in a2, truncation flag in a3 (explicit, never silent). */
static long urecv(unsigned long ep, uint64_t *buf, unsigned long cap, unsigned long *sender, unsigned long *qube,
                  unsigned long *ovf)
{
    register long r_a0 asm("a0") = (long)ep;
    register long r_a1 asm("a1") = (long)buf;
    register long r_a2 asm("a2") = (long)cap;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = V2_RECV;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3) : "r"(r_a7) : "memory");
    *sender = (unsigned long)r_a1;
    *qube = (unsigned long)r_a2;
    *ovf = (unsigned long)r_a3;
    return r_a0;
}

static long unotify(unsigned long t, unsigned long bits)
{
    return u_ecall3(V2_NOTIFY, (long)t, (long)bits, 0);
}

/* Single invoke path: all four args forwarded (a3 reaches the kernel;
 * MINT/GRANT/ELF_CHECK-style dst args are no longer dropped). */
static long u_invoke(long op, long a1, long a2, long a3)
{
    return u_ecall4(V2_INVOKE, op, a1, a2, a3);
}

/* Print low bytes of w[0..n): immediates only, no literals. */
static void uputs_n(const uint64_t *w, long n)
{
    for (long i = 0; i < n; i++)
        uputc((char)(w[i] & 0xFF));
    uputc('\n');
}

/* Decimal print (immediates only, no literals). */
__attribute__((section(".utext"), noinline)) static void uputdec(long v)
{
    if (v < 0)
    {
        uputc('-');
        v = -v;
    }
    if (v >= 10)
        uputdec(v / 10);
    uputc((char)('0' + (v % 10)));
}

#endif /* USER_ECALL_H */
