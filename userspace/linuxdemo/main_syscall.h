/*
 * main_syscall.h - raw Linux syscall wrappers and fixed-size output helpers.
 *
 * Verbatim split from linuxdemo/main.c; included only by main.c in the linuxdemo single-TU build.
 */
#ifndef LINUXDEMO_MAIN_SYSCALL_H
#define LINUXDEMO_MAIN_SYSCALL_H

static long lin(long nr, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = nr;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a7) : "memory");
    return r_a0;
}

/* Four arguments (prlimit64). a0..a3 are the rv64 argument registers; the
 * three-arg form above is kept for everything else because it is what most
 * calls need and the register set stays obvious. */
static long lin4(long nr, long a0, long a1, long a2, long a3)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = nr;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return r_a0;
}

/* Six arguments (mmap). a0..a5 are the rv64 argument registers. */
static long lin6(long nr, long a0, long a1, long a2, long a3, long a4, long a5)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a4 asm("a4") = a4;
    register long r_a5 asm("a5") = a5;
    register long r_a7 asm("a7") = nr;
    asm volatile("ecall" : "+r"(r_a0)
                 : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a4), "r"(r_a5), "r"(r_a7)
                 : "memory");
    return r_a0;
}

static long lin_write(int fd, const char *s, unsigned long n)
{
    return lin(LIN_SYS_WRITE, (long)fd, (long)s, (long)n);
}

/* strcmp for the utsname fields: same rule as everything else here, no libc. */
static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

/* Fixed-size literal, no strlen: the demo must not depend on anything but
 * the syscall boundary. Returns 0 when the whole string was written. */
static int say(const char *s, unsigned long n)
{
    return lin_write(1, s, n) == (long)n ? 0 : 1;
}

#define SAY(lit) (say((lit), sizeof(lit) - 1u))

#endif /* LINUXDEMO_MAIN_SYSCALL_H */
