/* kernel/stack_layout.h - private per-thread user stack registration (R1.1).
 *
 * Pure C, no asm, no CSR, no MMIO: host-testable (tests/test_stack_isolation.c)
 * and included by kernel/vm.c (the one TU that defines the model, guarded by
 * V2_STACK_LAYOUT_DEFINE), kernel/kboot.c and kernel/user.c (declarations
 * only). Mirrors the model-header pattern of kernel/frames.h / kernel/caps.h.
 *
 * Every U-mode thread owns a private stack window inside the single 2 MB VA
 * region at UBASE_STACK (one Sv39 level-1 entry, VPN[1] 8 of the 0x80000000
 * user half; mirrored in kernel/linker.ld as the .ustack output section).
 * vm.c builds one l0 table per thread from the registered spans and maps
 * ONLY that thread's own pages, so no thread can reach another's stack.
 *
 * The model stores a fixed [lo, hi) span per tid, registered once at boot
 * (pre-MMU) before pagetable_init() consumes it. It FAILS CLOSED on a bad
 * layout: vm_ustack_register() rejects an empty/misaligned span, a span
 * outside [UBASE_STACK, +V2_STACK_REGION), and a span that overlaps ANOTHER
 * tid's already-registered span. That is what makes the disjointness the
 * host test drives a real check instead of an assertion about values the
 * model stored verbatim; the QEMU cross-thread read proves it end to end.
 */
#ifndef V2_STACK_LAYOUT_H
#define V2_STACK_LAYOUT_H

#include <stdint.h>

#include "caps.h" /* V2_CAP_THREADS */

/* Private-stack VA region: 2 MB at VPN[1] index 8 (0x80000000 + 8*2MB). */
#define UBASE_STACK 0x81000000UL
#define V2_STACK_REGION (2UL * 1024UL * 1024UL)

/* Largest stack window a thread may register (page multiple). */
#define V2_STACK_MAX_PAGES (V2_STACK_REGION / 4096UL)

#ifdef V2_STACK_LAYOUT_DEFINE
/* Canonical model state (defined in kernel/vm.c, or by the host test). */
unsigned long v2_ustack_lo_[V2_CAP_THREADS];
unsigned long v2_ustack_hi_[V2_CAP_THREADS];

/* vm_ustack_register: record tid's private stack [base, base+len).
 * Returns 0 on success, -1 on a bad tid, a non-page-aligned base, a len
 * that is zero or not a page multiple, a span that is not wholly inside
 * [UBASE_STACK, UBASE_STACK + V2_STACK_REGION), or a span that overlaps an
 * already-registered window of a DIFFERENT tid. Re-registering the same tid
 * overwrites (boot calls each tid exactly once), so a tid may overlap its
 * own previous span. Every rejection leaves the model unchanged. */
int vm_ustack_register(int tid, const void *base, unsigned long len)
{
    unsigned long lo, hi;
    int o;
    if (tid < 0 || tid >= V2_CAP_THREADS)
        return -1;
    if (len == 0 || (len & 0xFFFUL) != 0)
        return -1;
    lo = (unsigned long)base;
    if ((lo & 0xFFFUL) != 0)
        return -1;
    if (lo < UBASE_STACK || lo > UBASE_STACK + V2_STACK_REGION)
        return -1;
    if (len > (UBASE_STACK + V2_STACK_REGION) - lo)
        return -1;
    hi = lo + len;
    /* Fail closed on a bad layout: reject an overlap with another tid's
     * registered window (v2_ustack_lo_[o] == 0 means unregistered; every
     * registered base is >= UBASE_STACK, so 0 is unambiguous). The same tid
     * may overwrite its own span, so it is skipped. */
    for (o = 0; o < V2_CAP_THREADS; o++) /* bound: V2_CAP_THREADS */
    {
        if (o == tid || v2_ustack_lo_[o] == 0)
            continue;
        if (lo < v2_ustack_hi_[o] && v2_ustack_lo_[o] < hi)
            return -1;
    }
    v2_ustack_lo_[tid] = lo;
    v2_ustack_hi_[tid] = hi;
    return 0;
}

/* Top (one past the last writable byte) of tid's registered stack, or NULL
 * when the tid has no registration. */
const void *vm_ustack_top(int tid)
{
    if (tid < 0 || tid >= V2_CAP_THREADS || v2_ustack_lo_[tid] == 0)
        return 0;
    return (const void *)v2_ustack_hi_[tid];
}

/* Low byte (base) of tid's registered stack, or 0 when unregistered. */
unsigned long vm_ustack_lo(int tid)
{
    if (tid < 0 || tid >= V2_CAP_THREADS)
        return 0;
    return v2_ustack_lo_[tid];
}

/* One past the last byte of tid's registered stack, or 0 when unregistered. */
unsigned long vm_ustack_hi(int tid)
{
    if (tid < 0 || tid >= V2_CAP_THREADS)
        return 0;
    return v2_ustack_hi_[tid];
}
#else
extern unsigned long v2_ustack_lo_[V2_CAP_THREADS];
extern unsigned long v2_ustack_hi_[V2_CAP_THREADS];
int vm_ustack_register(int tid, const void *base, unsigned long len);
const void *vm_ustack_top(int tid);
unsigned long vm_ustack_lo(int tid);
unsigned long vm_ustack_hi(int tid);
#endif

#endif /* V2_STACK_LAYOUT_H */
