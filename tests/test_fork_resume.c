/* tests/test_fork_resume.c - R1.7/K5: FORK must resume the child at the
 * parent's POST-ecall PC (dispatch in kernel/syscall.c already advanced
 * sepc, so adding +4 made the child skip an instruction) and give the child
 * its OWN private stack (R1.1), not the parent's.
 *
 * Host-only: kernel/syscall_proc.c host-compiles with stub siblings, so this
 * drives the REAL FORK path. */
#include <stdint.h>
#include <stdio.h>

#include "../kernel/kinternal.h"
#include "../kernel/syscall_proc.c"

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
v2_caps_t caps;
uint8_t qube_of[NTHREADS];
int cur;
uint64_t u_sp[NTHREADS];

void frame_teardown_owned(unsigned long t, unsigned long f)
{
    (void)t;
    (void)f;
}
unsigned long build_child_vspace(unsigned long parent, unsigned long child)
{
    (void)parent;
    (void)child;
    return 0x1000UL;
}
void v2_pte_install(unsigned long t, unsigned long vpn, unsigned long frame, unsigned long rights)
{
    (void)t;
    (void)vpn;
    (void)frame;
    (void)rights;
}
void v2_cow_write_protect(unsigned long parent, unsigned long child)
{
    (void)parent;
    (void)child;
}
void v2_pte_sync(unsigned long t)
{
    (void)t;
}
void v2_sfence_all(void)
{
}
/* Referenced by SPAWN/EXEC cases of the same TU (not exercised here). */
int initrd_lookup(uint32_t idx, const uint8_t **out_ptr, uint32_t *out_size)
{
    (void)idx;
    (void)out_ptr;
    (void)out_size;
    return -1;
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

static void reset_state(void)
{
    int t, i;
    for (t = 0; t < NTHREADS; t++)
    {
        threads[t].state = T_PARKED;
        qube_of[t] = 0;
        u_sp[t] = 0x81000000UL + (uint64_t)t * 0x1000UL;
        for (i = 0; i < 32; i++)
            threads[t].regs[i] = 0;
        for (i = 0; i < V2_CAP_SLOTS; i++)
            caps.caps[t][i].valid = 0;
        for (i = 0; i < V2_VPN_SLOTS; i++)
            caps.vm[t][i].valid = 0;
    }
    threads[0].state = T_RUNNABLE;
    cur = 0;
}

int main(void)
{
    uint64_t post_ecall = 0x80800120UL;

    reset_state();
    threads[4].state = T_DEAD; /* recycle candidate */
    threads[0].sepc = post_ecall;      /* dispatch already advanced past ecall */
    threads[0].regs[2] = u_sp[0];      /* parent's sp (its own stack) */
    threads[0].regs[10] = 0xdead;      /* a0: returned child tid from parent's view */

    CHECK(syscall_proc_invoke(V2_INV_FORK, 0, 0, 0) == 4);
    CHECK(threads[4].state == T_RUNNABLE);
    /* Post-ecall PC verbatim: NOT post_ecall + 4. */
    CHECK(threads[4].sepc == post_ecall);
    /* Child's OWN stack (R1.1), not the parent's. */
    CHECK(threads[4].regs[2] == u_sp[4]);
    CHECK(threads[4].regs[2] != threads[0].regs[2]);
    /* Child's return convention. */
    CHECK(threads[4].regs[10] == 0);   /* child sees fork() == 0 */
    CHECK(threads[4].regs[11] == 0);   /* parent tid in a1 */

    printf("PASS: test_fork_resume\n");
    return 0;
}
