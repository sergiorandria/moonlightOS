/*
 * syscall_vspace.h - borrowed address spaces and cross-VSpace copies.
 *
 * Verbatim split from syscall.c; included only by syscall.c as the
 * single kernel translation unit. Not standalone: shares thread table,
 * capability tables and helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_VSPACE_H
#define SYSCALL_VSPACE_H

/* ---- Borrowed address space (one home for a security-critical dance) ----
 * A cross-VSpace copy must run with the TARGET thread's page table active and
 * SUM open, and must leave no trace of either. That is four CSR writes, two
 * fences and an ordering rule (SIE off BEFORE satp moves, restored only after
 * it is back), and it used to be written out twice in this file - two copies
 * of the exact sequence a future edit could get wrong in only one place.
 *
 * Why it is safe: every VSpace maps the kernel image + trap stack through the
 * same l1_t[t][1] -> l0_k, so S-mode keeps executing across the switch, and
 * SIE is masked so no trap can reschedule with a satp that disagrees with
 * `cur`. Mirrors seL4's switch-to-receiver IPC copy.
 *
 * Fail closed: a tid with no VSpace (or an out-of-range one) refuses the
 * borrow, because a zero satp would turn the user pointer into a physical
 * address and write kernel memory. Callers must copy nothing when borrow
 * fails - that is why it returns the verdict instead of just doing it. */
typedef struct
{
    uint64_t satp;    /* caller's satp, restored on return */
    uint64_t sstatus; /* caller's sstatus: SIE state + SUM, restored last */
} vspace_borrow_t;

static int vspace_borrow(unsigned long tid, vspace_borrow_t *b)
{
    if (!b || tid >= (unsigned long)NTHREADS || threads[tid].vspace_root_ppn == 0)
        return 0;
    asm volatile("csrr %0, sstatus" : "=r"(b->sstatus));
    asm volatile("csrc sstatus, %0" ::"r"(1UL << 1) : "memory"); /* SIE off */
    asm volatile("csrr %0, satp" : "=r"(b->satp));
    asm volatile("csrw satp, %0" ::"r"(threads[tid].vspace_root_ppn) : "memory");
    asm volatile("sfence.vma" ::: "memory");
    sum_on();
    return 1;
}

/* Restores sstatus last: writing it brings SIE and SUM back in one move, so
 * there is no window where the caller's satp is active with SUM still open. */
static void vspace_return(const vspace_borrow_t *b)
{
    sum_off();
    asm volatile("csrw satp, %0" ::"r"(b->satp) : "memory");
    asm volatile("sfence.vma" ::: "memory");
    asm volatile("csrw sstatus, %0" ::"r"(b->sstatus) : "memory");
}

/* Cross-VSpace variant of u_copy_out: write `n` words into thread `tid`'s
 * buffer `ud` while the CALLER's address space is active. The direct IPC
 * handoff delivers into the RECEIVER's buffer, which after R1.1 lives in the
 * receiver's PRIVATE stack — a VA the sender's page table does not map. Words,
 * not bytes: this is the per-message delivery path and the buffer is 8-byte
 * aligned by construction (v2_send_range_ok rejects anything else). */
void u_copy_out_to(unsigned long tid, uintptr_t ud, const uint64_t *ks, unsigned long n)
{
    vspace_borrow_t b;
    unsigned long i;
    if (!vspace_borrow(tid, &b))
        return; /* fail closed: a zero satp would write to physical `ud` */
    for (i = 0; i < n; i++) /* bound: n (<= stored len <= V2_MSG_MAX) */
        ((volatile uint64_t *)ud)[i] = ks[i];
    vspace_return(&b);
}

/* Byte-granular sibling: the Linux startup stack is a structure with strings
 * and pointers in it, not an array of words, so it cannot use the word loop
 * above. Same borrow/return discipline. */
void u_copy_bytes_to(unsigned long tid, uintptr_t ud, const void *ks, unsigned long n)
{
    vspace_borrow_t b;
    const uint8_t *s = (const uint8_t *)ks;
    unsigned long i;
    if (!vspace_borrow(tid, &b))
        return;
    for (i = 0; i < n; i++) /* bound: n (caller's buffer) */
        ((volatile uint8_t *)ud)[i] = s[i];
    vspace_return(&b);
}

/* Read from thread `tid`'s address space while the caller's is active. Used
 * to verify a cross-VSpace write landed (the Linux startup stack), which is
 * otherwise unobservable from the kernel's own VSpace. */
void u_read_bytes_to(unsigned long tid, void *kd, uintptr_t us, unsigned long n)
{
    vspace_borrow_t b;
    uint8_t *d = (uint8_t *)kd;
    unsigned long i;
    if (!vspace_borrow(tid, &b))
        return;
    for (i = 0; i < n; i++) /* bound: n */
        d[i] = ((const volatile uint8_t *)us)[i];
    vspace_return(&b);
}

#endif /* SYSCALL_VSPACE_H */
