/*
 * linux_abi_core.h - static asserts, personality check and user range validation.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_CORE_H
#define LINUX_ABI_CORE_H

/* The limit numbers are constants a program reads, so they must be the real
 * kernel bounds and not a second copy of them that drifts. */
_Static_assert(LIN_RLIMIT_NPROC_VAL == (uint64_t)NTHREADS, "RLIMIT_NPROC must be the thread table size");
_Static_assert(LIN_RLIMIT_AS_VAL == (uint64_t)V2_VPN_SLOTS * 4096ULL, "RLIMIT_AS must be one user window");
_Static_assert(LIN_RLIMIT_STACK_VAL == LIN_RLIMIT_AS_VAL, "no stack can outgrow the window");
/* The Linux image base must be the loader's window base: brk, the user range
 * check and the loader all speak V2_U_END, and a personality that placed
 * images anywhere else would map pages its own translator then rejects. */
_Static_assert(LINUX_IMAGE_BASE == (unsigned long)V2_U_END, "Linux image base must be the user window base");

/* Byte copies to/from a user buffer live in syscall.c (u_read_bytes,
 * u_write_bytes) so the SUM-window discipline stays in the one file that
 * owns it. Both are bounded byte loops; the range is validated here first.
 *
 * There is deliberately no "the Linux thread" state here: the tag lives in
 * threads[].personality, which the spawn path sets. That is what makes the
 * personality per-thread in practice and not just in the comment, and it is
 * the part a Starnix-style userspace server keeps unchanged. */
int linux_abi_active(int tid)
{
    return tid >= 0 && tid < NTHREADS &&
           threads[tid].personality == LINUX_PERSONALITY;
}

/* Byte-range validation, model-first: every page the range touches must have
 * a mapping with the rights the direction needs in the caps model (the caps
 * model is the only authority in this kernel - PTEs are never trusted as
 * flags), and the range must live in this thread's user window - or in its
 * private stack window, which is RW+U for the owner only and outside the
 * caps window for native threads (a native libc sigpending mask on the
 * stack must validate just like a Linux thread's in-window stack does).
 * v2_send_range_ok cannot be reused here: it is word-granular and capped at
 * V2_MSG_MAX words, which a real string outgrows immediately. Fail closed on
 * overflow. `need` is V2_RIGHT_R for a buffer the kernel reads, V2_RIGHT_W
 * for one it writes (read-only text must refuse a copy-out, or a program
 * could hide its own code from a later check), 0 for `is it mapped at all`
 * (mprotect). */
static int lin_range_ok(int tid, uintptr_t ua, unsigned long n, unsigned long need)
{
    unsigned long first, last, vpn;
    if (n == 0)
        return 1;
    if (ua + n < ua)
        return 0; /* wrapped */
    if (tid >= 0 && tid < NTHREADS)
    {
        unsigned long lo = vm_ustack_lo(tid);
        unsigned long hi = vm_ustack_hi(tid);
        if (lo != 0 && ua >= lo && ua + n <= hi)
            return (need & ~(V2_RIGHT_R | V2_RIGHT_W)) == 0; /* stack is RW, never X */
    }
    if (ua < V2_U_END)
        return 0;
    if (ua + n > V2_U_END + (unsigned long)V2_VPN_SLOTS * 4096UL)
        return 0;
    first = (ua - V2_U_END) >> 12;
    last = (ua + n - 1 - V2_U_END) >> 12;
    for (vpn = first; vpn <= last; vpn++) /* bound: one thread's window */
    {
        int m = v2_vm_find(&caps, (unsigned long)tid, vpn);
        if (m < 0 || (caps.vm[tid][m].rights & need) != need)
            return 0;
    }
    return 1;
}

#endif /* LINUX_ABI_CORE_H */
