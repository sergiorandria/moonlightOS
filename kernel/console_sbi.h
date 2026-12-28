/*
 * console_sbi.h - legacy SBI ids and ecall trampoline.
 *
 * Verbatim split from console.c; included only by console.c in the
 * kernel single-TU build. Not standalone: shares SBI helper, log
 * ring and boot-log flag defined in earlier unity headers.
 */
#ifndef CONSOLE_SBI_H
#define CONSOLE_SBI_H

/* ---- SBI (legacy EIDs; OpenSBI serves M-mode) ---- */
#define SBI_SET_TIMER 0
#define SBI_CONSOLE_PUTCHAR 1

static long sbi_ecall(long eid, long fid, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a6 asm("a6") = fid;
    register long r_a7 asm("a7") = eid;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1) : "r"(r_a2), "r"(r_a6), "r"(r_a7) : "memory");
    return r_a0;
}

#endif /* CONSOLE_SBI_H */
