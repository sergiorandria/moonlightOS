/*
 * syscall_copy.h - SUM window and validated user copies.
 *
 * Verbatim split from syscall.c; included only by syscall.c as the
 * single kernel translation unit. Not standalone: shares thread table,
 * capability tables and helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_COPY_H
#define SYSCALL_COPY_H

/* ---- User copy (both directions, V2_DESIGN Sec.4): validate-then-copy.
 * S runs with SUM=0; the window is opened only for the bounded copy loop
 * after the range check passed. Raw dereference of a user pointer
 * anywhere else is a bug. SEND needs R (whole U range), RECV needs W
 * (data region: text is RX, enforced by v2_recv_range_ok). */
static void sum_on(void)
{
    asm volatile("csrs sstatus, %0" ::"r"(1UL << 18) : "memory");
}

static void sum_off(void)
{
    asm volatile("csrc sstatus, %0" ::"r"(1UL << 18) : "memory");
}

/* bound: len (caller-checked <= V2_MSG_MAX for IN; <= stored len for OUT) */
void u_copy_in(uint64_t *kd, uintptr_t us, unsigned long len)
{
    sum_on();
    for (unsigned long i = 0; i < len; i++)
        kd[i] = ((const volatile uint64_t *)us)[i];
    sum_off();
}

/* Byte-granularity read out of a user buffer, for the Linux ABI personality's
 * write(2). Owns the same SUM-window discipline as the word copies above:
 * validate at the call site, open SUM for exactly the bounded loop, close it.
 * bound: n (caller-capped to LINUX_WRITE_MAX before the call) */
void u_read_bytes(void *kd, uintptr_t us, unsigned long n)
{
    uint8_t *d = (uint8_t *)kd;
    sum_on();
    for (unsigned long i = 0; i < n; i++)
        d[i] = ((const volatile uint8_t *)us)[i];
    sum_off();
}

/* Byte-granularity write into a user buffer, for the Linux ABI personality's
 * uname(2). The mirror of u_read_bytes, with the same discipline: the range
 * was validated at the call site (caps model, W right) before this loop opens
 * SUM for exactly n bytes.
 * bound: n (caller-fixed to one utsname: LIN_UTS_BYTES) */
void u_write_bytes(const void *ks, uintptr_t ud, unsigned long n)
{
    const uint8_t *s = (const uint8_t *)ks;
    sum_on();
    for (unsigned long i = 0; i < n; i++)
        ((volatile uint8_t *)ud)[i] = s[i];
    sum_off();
}

/* bound: n (<= stored msg len <= V2_MSG_MAX) */
void u_copy_out(uintptr_t ud, const uint64_t *ks, unsigned long n)
{
    sum_on();
    for (unsigned long i = 0; i < n; i++)
        ((volatile uint64_t *)ud)[i] = ks[i];
    sum_off();
}

#endif /* SYSCALL_COPY_H */
