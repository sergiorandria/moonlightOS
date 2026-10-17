/* tests/test_stack_isolation.c - host model test for kernel/stack_layout.h
 * (R1.1: every U-mode thread owns a PRIVATE stack window inside the single
 * 2 MB VA region at UBASE_STACK; no two windows may overlap).
 *
 * The model header is stateful: exactly one TU defines it
 * (V2_STACK_LAYOUT_DEFINE), which kernel/vm.c does for the kernel build and
 * this test does for the host build. That keeps the register/top/lo/hi
 * surface identical in both, so a regression in the bounds/validation rules
 * is caught here without linking any CSR/MMIO kernel code.
 *
 * Run: clang -Wall -Wextra -Werror -o /tmp/test_stack_isolation \
 *          tests/test_stack_isolation.c && /tmp/test_stack_isolation
 */
#include <stdio.h>
#include <stdlib.h>

#define V2_STACK_LAYOUT_DEFINE
#include "../kernel/stack_layout.h"

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                                        \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

/* Fresh model: the definitions live in this TU (V2_STACK_LAYOUT_DEFINE). */
static void reset_model(void)
{
    for (int t = 0; t < V2_CAP_THREADS; t++)
    {
        v2_ustack_lo_[t] = 0;
        v2_ustack_hi_[t] = 0;
    }
}

/* The region is exactly one Sv39 level-1 entry (2 MB) at a page boundary. */
static void test_region_geometry(void)
{
    CHECK((UBASE_STACK & 0xFFFUL) == 0);
    CHECK((V2_STACK_REGION & 0xFFFUL) == 0);
    CHECK(V2_STACK_REGION == 2UL * 1024UL * 1024UL);
    CHECK(V2_STACK_MAX_PAGES * 4096UL == V2_STACK_REGION);
}

/* A registration round-trips through lo/hi/top, and top is one past the end
 * (inside the tid's own range, never at/below its base). */
static void test_register_roundtrip(void)
{
    unsigned long base = UBASE_STACK + 0x4000;
    reset_model();

    CHECK(vm_ustack_register(3, (const void *)base, 0x2000UL) == 0);
    CHECK(vm_ustack_lo(3) == base);
    CHECK(vm_ustack_hi(3) == base + 0x2000UL);
    CHECK(vm_ustack_top(3) == (const void *)(base + 0x2000UL));
    CHECK(vm_ustack_top(3) > (const void *)(uintptr_t)vm_ustack_lo(3));

    /* Re-registering the same tid overwrites (boot registers each tid once,
     * but the model must be well defined either way). */
    CHECK(vm_ustack_register(3, (const void *)UBASE_STACK, 0x1000UL) == 0);
    CHECK(vm_ustack_lo(3) == UBASE_STACK);
    CHECK(vm_ustack_hi(3) == UBASE_STACK + 0x1000UL);
}

/* Full layout: one window per tid, all inside the region, pairwise disjoint.
 * With the model now failing closed on overlaps, a successful registration
 * of this 11-window layout is itself the R1.1 property; the pairwise checks
 * below confirm lo/hi/top stay self-consistent. */
static void test_layout_disjoint(void)
{
    reset_model();
    for (int t = 0; t < V2_CAP_THREADS; t++)
    {
        unsigned long base = UBASE_STACK + (unsigned long)t * 0x2000UL;
        CHECK(vm_ustack_register(t, (const void *)base, 0x1000UL) == 0);
    }
    for (int a = 0; a < V2_CAP_THREADS; a++)
    {
        CHECK(vm_ustack_lo(a) >= UBASE_STACK);
        CHECK(vm_ustack_hi(a) <= UBASE_STACK + V2_STACK_REGION);
        CHECK(vm_ustack_hi(a) > vm_ustack_lo(a));
        CHECK(vm_ustack_top(a) == (const void *)vm_ustack_hi(a));
        for (int b = a + 1; b < V2_CAP_THREADS; b++)
            CHECK(vm_ustack_hi(a) <= vm_ustack_lo(b) || vm_ustack_hi(b) <= vm_ustack_lo(a));
    }
}

/* The model MUST fail closed on a bad layout. This is what makes the
 * disjointness above a real check: an overlapping window is rejected by the
 * model, not merely asserted about stored values. Every rejection leaves the
 * model unchanged, and a same-tid re-registration may overlap its own span. */
static void test_overlap_rejected(void)
{
    reset_model();
    /* First registration succeeds. tid 0 owns [0x1000, 0x3000). */
    CHECK(vm_ustack_register(0, (const void *)(UBASE_STACK + 0x1000UL), 0x2000UL) == 0);
    /* Another tid overlapping the low page. */
    CHECK(vm_ustack_register(1, (const void *)UBASE_STACK, 0x2000UL) == -1);
    /* Another tid overlapping the high page. */
    CHECK(vm_ustack_register(2, (const void *)(UBASE_STACK + 0x2000UL), 0x1000UL) == -1);
    /* Fully containing the registered span. */
    CHECK(vm_ustack_register(3, (const void *)UBASE_STACK, 0x4000UL) == -1);
    /* Contained inside the registered span. */
    CHECK(vm_ustack_register(4, (const void *)(UBASE_STACK + 0x1800UL), 0x1000UL) == -1);
    /* No rejected registration left a trace. */
    CHECK(vm_ustack_lo(1) == 0 && vm_ustack_hi(1) == 0);
    CHECK(vm_ustack_lo(2) == 0 && vm_ustack_hi(2) == 0);
    CHECK(vm_ustack_lo(3) == 0 && vm_ustack_hi(3) == 0);
    CHECK(vm_ustack_lo(4) == 0 && vm_ustack_hi(4) == 0);
    CHECK(vm_ustack_lo(0) == UBASE_STACK + 0x1000UL && vm_ustack_hi(0) == UBASE_STACK + 0x3000UL);
    /* Adjacent (touching, non-overlapping) windows are legal. */
    CHECK(vm_ustack_register(5, (const void *)(UBASE_STACK + 0x3000UL), 0x1000UL) == 0);
    CHECK(vm_ustack_register(6, (const void *)UBASE_STACK, 0x1000UL) == 0);
    /* Re-registering the SAME tid may overlap its own old span (overwrite). */
    CHECK(vm_ustack_register(0, (const void *)(UBASE_STACK + 0x1000UL), 0x1000UL) == 0);
    CHECK(vm_ustack_lo(0) == UBASE_STACK + 0x1000UL && vm_ustack_hi(0) == UBASE_STACK + 0x2000UL);
}

/* Every malformed registration fails closed (-1) and leaves no trace. */
static void test_bad_args_fail_closed(void)
{
    reset_model();

    /* tid out of range, both ends. */
    CHECK(vm_ustack_register(-1, (const void *)UBASE_STACK, 0x1000UL) == -1);
    CHECK(vm_ustack_register(V2_CAP_THREADS, (const void *)UBASE_STACK, 0x1000UL) == -1);
    /* Misaligned base. */
    CHECK(vm_ustack_register(0, (const void *)(UBASE_STACK + 1UL), 0x1000UL) == -1);
    /* Zero length and a non-page-multiple length. */
    CHECK(vm_ustack_register(0, (const void *)UBASE_STACK, 0UL) == -1);
    CHECK(vm_ustack_register(0, (const void *)UBASE_STACK, 0x1001UL) == -1);
    /* Base below the region. */
    CHECK(vm_ustack_register(0, (const void *)(UBASE_STACK - 0x1000UL), 0x1000UL) == -1);
    /* Span that crosses the region end. */
    CHECK(vm_ustack_register(0, (const void *)(UBASE_STACK + V2_STACK_REGION - 0x1000UL), 0x2000UL) == -1);
    /* Base at (or past) the region end. */
    CHECK(vm_ustack_register(0, (const void *)(UBASE_STACK + V2_STACK_REGION), 0x1000UL) == -1);

    /* Nothing above may have registered: the tid stays empty. */
    CHECK(vm_ustack_lo(0) == 0);
    CHECK(vm_ustack_hi(0) == 0);
    CHECK(vm_ustack_top(0) == 0);

    /* The whole region as one window is legal, and a later bad register must
     * not disturb it. */
    CHECK(vm_ustack_register(0, (const void *)UBASE_STACK, V2_STACK_REGION) == 0);
    CHECK(vm_ustack_lo(0) == UBASE_STACK);
    CHECK(vm_ustack_hi(0) == UBASE_STACK + V2_STACK_REGION);
    CHECK(vm_ustack_register(0, (const void *)(UBASE_STACK - 0x1000UL), 0x1000UL) == -1);
    CHECK(vm_ustack_lo(0) == UBASE_STACK);
    CHECK(vm_ustack_hi(0) == UBASE_STACK + V2_STACK_REGION);
}

/* Unregistered tids read as empty (top NULL, lo/hi 0), including a bad tid. */
static void test_unregistered(void)
{
    reset_model();
    CHECK(vm_ustack_top(V2_CAP_THREADS - 1) == 0);
    CHECK(vm_ustack_lo(V2_CAP_THREADS - 1) == 0);
    CHECK(vm_ustack_hi(V2_CAP_THREADS - 1) == 0);
    CHECK(vm_ustack_top(-1) == 0);
    CHECK(vm_ustack_lo(-1) == 0);
    CHECK(vm_ustack_hi(-1) == 0);
}

int main(void)
{
    test_region_geometry();
    test_register_roundtrip();
    test_layout_disjoint();
    test_overlap_rejected();
    test_bad_args_fail_closed();
    test_unregistered();
    printf("test_stack_isolation: PASS\n");
    return 0;
}
