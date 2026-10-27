/* tests/test_qube_destroy_auth.c - QDESTROY caller authority (C1) and the
 * R1.3 teardown revocation (a destroyed tid keeps no IRQ route, no enabled
 * PLIC bit, no device leaves).
 *
 * Host-only: syscall_qube.c and irq.c both host-compile (irq.c's MMIO/trap
 * paths are __riscv-guarded, test_irq.c precedent), so the QDESTROY path here
 * drives the REAL route/PLIC code. vm.c does not host-compile (CSR
 * intrinsics), so vm_clear_device_leaves is stubbed and its invocation is
 * asserted; the device-leaf policy itself is covered by dev_leaves.h's
 * pure helper (tests/test_dev_leaves.c). */
#include <stdint.h>
#include <stdio.h>

#include "../kernel/kinternal.h"
#include "../kernel/syscall_qube.c"
#include "../kernel/irq.c"
#include "../kernel/dev_leaves.h"

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

/* ---- kernel globals owned by other TUs (stubs for host) ---- */
uctx_t threads[NTHREADS];
v2_ep_t eps[V2_NEP];
v2_caps_t caps;
uint8_t qube_of[NTHREADS];
unsigned long qube_next;
int cur;
uint64_t u_sp[NTHREADS];

void kputs(const char *s)
{
    (void)s;
}
void kputdec(unsigned long v)
{
    (void)v;
}
/* R1.5: the reclaim core calls frame_teardown_owned once per frame the tid
 * names (mappings + non-root caps); record it so the v2_tid_reclaim vector
 * can assert the footprint was really torn down. */
static int teardown_calls[NTHREADS];
void frame_teardown_owned(unsigned long t, unsigned long f)
{
    (void)f;
    if (t < (unsigned long)NTHREADS)
        teardown_calls[t]++;
}
void v2_pte_clear(unsigned long t, unsigned long vpn)
{
    (void)t;
    (void)vpn;
}
void v2_pte_sync(unsigned long t)
{
    (void)t;
}
void v2_sfence_all(void)
{
}
/* R1.3 device-leaf revocation: vm.c does not host-compile, so record every
 * call and assert it happened once per dying tid. The leaf-set policy it
 * consumes is dev_leaves.h's pure helper (tests/test_dev_leaves.c). */
static int vm_clear_calls[NTHREADS];
static int vm_clear_total;
void vm_clear_device_leaves(int tid)
{
    if (tid >= 0 && tid < NTHREADS)
        vm_clear_calls[tid]++;
    vm_clear_total++;
}
int initrd_lookup(uint32_t idx, const uint8_t **out_ptr, uint32_t *out_size)
{
    (void)idx;
    (void)out_ptr;
    (void)out_size;
    return -1;
}
/* R2.5: teardown must drop the dying tid's wait-for edges. Record calls so
 * the reclaim vector can assert it (the graph itself is pinned by
 * test_ipc_production). */
static int deadlock_end_calls[NTHREADS];
void ipc_deadlock_wait_end(int waiter)
{
    if (waiter >= 0 && waiter < NTHREADS)
        deadlock_end_calls[waiter]++;
}
int v2_elf_load(const uint8_t *a, size_t b, v2_caps_t *c, unsigned long d, uint64_t *e, uint64_t *f)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)e;
    (void)f;
    return -1;
}
unsigned long build_child_vspace(unsigned long a, unsigned long b)
{
    (void)a;
    (void)b;
    return 0;
}
/* Shadows kernel/syscall.c:46 (same bounded scan over the same table);
 * syscall.c does not link on host (scheduler deps). The authority
 * OR-decision under test lives in syscall_qube.c, not here. */
int qube_has_qx(unsigned long tid)
{
    int s;
    if (tid >= (unsigned long)NTHREADS)
        return 0;
    for (s = 0; s < V2_CAP_SLOTS; s++)
    {
        if (caps.caps[tid][s].valid && (caps.caps[tid][s].rights & V2_RIGHT_QX))
            return 1;
    }
    return 0;
}

static void reset_state(void)
{
    for (int t = 0; t < NTHREADS; t++)
    {
        for (int r = 0; r < 32; r++)
            threads[t].regs[r] = 0;
        threads[t].state = T_RUNNABLE;
        threads[t].wait_kind = V2_WK_NONE;
        threads[t].ipc_ptr = 0;
        threads[t].ipc_cap = 0;
        threads[t].notify = 0;
        threads[t].vspace_root_ppn = 0;
        qube_of[t] = 0;
        u_sp[t] = 0;
        v2_ep_init(&eps[t]);
        deadlock_end_calls[t] = 0;
    }
    for (int t = 0; t < V2_CAP_THREADS; t++)
        for (int s = 0; s < V2_CAP_SLOTS; s++)
            caps.caps[t][s].valid = 0;
    qube_next = 2;
    cur = 0;
}

int main(void)
{
    uint8_t tid = 0, kind = 0;
    uint64_t bits = 0;

    /* Attacker in qube 3, no caps, destroys qube 2 -> must fail closed. */
    reset_state();
    irq_init();
    for (int t = 0; t < NTHREADS; t++)
        vm_clear_calls[t] = 0;
    vm_clear_total = 0;
    qube_of[1] = 2;
    threads[1].state = T_RUNNABLE;
    qube_of[2] = 3;
    threads[2].state = T_RUNNABLE;
    cur = 2;
    /* The victim owns an IRQ route + an enabled PLIC line. */
    CHECK(irq_bind(5, 1, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    irq_plic_enable(5);
    CHECK(syscall_qube_invoke(V2_INV_QDESTROY, 2, 0, 0) == V2_ERR_INVALID);
    CHECK(threads[1].state == T_RUNNABLE); /* victim untouched */
    /* Fail closed: a rejected destroy revokes NOTHING. */
    CHECK(irq_lookup(5, &tid, &kind, &bits));
    CHECK(tid == 1 && kind == IRQ_KIND_NET && bits == NET_IRQ_BIT);
    CHECK(irq_plic_is_enabled(5));
    CHECK(vm_clear_calls[1] == 0);

    /* Owner (same-qube member) destroys own qube -> succeeds. */
    reset_state();
    irq_init();
    for (int t = 0; t < NTHREADS; t++)
        vm_clear_calls[t] = 0;
    vm_clear_total = 0;
    qube_of[1] = 2;
    threads[1].state = T_RUNNABLE;
    qube_of[2] = 2;
    threads[2].state = T_RUNNABLE;
    cur = 2;
    /* Dying tid 1 owns a net route; dying tid 2 (the caller) owns an input
     * route; both lines are PLIC-enabled. Survivor tid 3 (base qube 0) owns a
     * route + line that teardown must leave alone. */
    CHECK(irq_bind(5, 1, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    CHECK(irq_bind(9, 2, IRQ_KIND_INPUT, KBD_IRQ_BIT) == 0);
    CHECK(irq_bind(3, 3, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    irq_plic_enable(5);
    irq_plic_enable(9);
    irq_plic_enable(3);
    CHECK(syscall_qube_invoke(V2_INV_QDESTROY, 2, 0, 0) == V2_OK);
    CHECK(threads[1].state == T_DEAD && threads[2].state == T_DEAD);
    /* (a) each dying tid's route is unbound (irq_lookup finds none). */
    CHECK(!irq_lookup(5, &tid, &kind, &bits));
    CHECK(!irq_lookup(9, &tid, &kind, &bits));
    /* (b) each dying tid's PLIC enable bit is clear. */
    CHECK(!irq_plic_is_enabled(5));
    CHECK(!irq_plic_is_enabled(9));
    /* (c) device leaves are cleared, once per dying tid, and not for a
     * surviving tid. */
    CHECK(vm_clear_calls[1] == 1);
    CHECK(vm_clear_calls[2] == 1);
    CHECK(vm_clear_calls[3] == 0);
    /* (d) each dying tid's wait-for edges are dropped; the survivor's are
     * not touched. */
    CHECK(deadlock_end_calls[1] == 1);
    CHECK(deadlock_end_calls[2] == 1);
    CHECK(deadlock_end_calls[3] == 0);
    /* The survivor's route + line are untouched. */
    CHECK(irq_lookup(3, &tid, &kind, &bits));
    CHECK(tid == 3);
    CHECK(irq_plic_is_enabled(3));

    /* QX holder in qube 3 destroys qube 2 -> succeeds. */
    reset_state();
    qube_of[1] = 2;
    threads[1].state = T_RUNNABLE;
    qube_of[2] = 3;
    threads[2].state = T_RUNNABLE;
    caps.caps[2][0].valid = 1;
    caps.caps[2][0].rights = V2_RIGHT_QX;
    cur = 2;
    CHECK(syscall_qube_invoke(V2_INV_QDESTROY, 2, 0, 0) == V2_OK);
    CHECK(threads[1].state == T_DEAD);

    /* R1.5 fatal-fault reclaim: the fault path calls v2_tid_reclaim(), which
     * QDESTROY now also uses. Drive it directly on a live tid that names two
     * frames (one mapping, one cap-only) and owns an IRQ route + enabled
     * line: everything must be released and the slot left T_DEAD so a later
     * SPAWN can reuse it. This is the assertion that goes RED if the reclaim
     * call is disabled (frames park-leak instead of being reclaimed). */
    reset_state();
    irq_init();
    vm_clear_total = 0;
    for (int t = 0; t < NTHREADS; t++)
    {
        vm_clear_calls[t] = 0;
        teardown_calls[t] = 0;
    }
    threads[1].state = T_RUNNABLE;
    qube_of[1] = 3;
    caps.vm[1][0].valid = 1;
    caps.vm[1][0].vpn = 0;
    caps.vm[1][0].frame = 7;
    caps.vm[1][0].rights = V2_RIGHT_RW;
    caps.caps[1][0].valid = 1;
    caps.caps[1][0].obj = 8;
    caps.caps[1][0].rights = V2_RIGHT_RW;
    caps.caps[1][0].root = 0;
    CHECK(irq_bind(5, 1, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    irq_plic_enable(5);
    CHECK(v2_tid_reclaim(1) == 2); /* mapping frame 7 + cap frame 8 */
    CHECK(threads[1].state == T_DEAD);
    CHECK(qube_of[1] == 0);
    /* Both frames this tid named were submitted to the teardown (the stub
     * records the calls; the real frame_teardown_owned drops the caps). */
    CHECK(teardown_calls[1] == 2);
    CHECK(vm_clear_calls[1] == 1);
    CHECK(deadlock_end_calls[1] == 1);
    CHECK(!irq_lookup(5, &tid, &kind, &bits));
    CHECK(!irq_plic_is_enabled(5));
    /* A bad tid is a fail-closed no-op. */
    CHECK(v2_tid_reclaim((unsigned long)NTHREADS) == 0);
    CHECK(deadlock_end_calls[1] == 1);

    /* Label 0 still rejected (existing behavior preserved). */
    reset_state();
    cur = 0;
    CHECK(syscall_qube_invoke(V2_INV_QDESTROY, 0, 0, 0) == V2_ERR_INVALID);

    printf("PASS: test_qube_destroy_auth\n");
    return 0;
}
