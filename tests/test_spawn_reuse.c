/* tests/test_spawn_reuse.c - R1.6/K7: SPAWN slot reuse must reclaim every
 * frame the previous life named, including a frame named ONLY by a non-root
 * cap. SPAWN's reuse snapshot used to read caps.vm only, so such a frame was
 * dropped (the reference is wiped right after) without teardown and leaked
 * the pool over spawn/reap cycles. FORK/QCREATE already named both sources.
 *
 * Host-only: kernel/syscall_proc.c host-compiles (the RISC-V bits live in
 * vm.c/elf.c), so this drives the REAL SPAWN path with stub siblings. The
 * frame teardown is recorded, not faked, so reverting the snapshot to a
 * vm-only loop makes the cap-only assertions fail. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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
/* Console: the LINUX_SPAWN tag prints one line (kernel/console.c in the real
 * build). This test owns the frame-teardown contract, not the log, so the
 * line is dropped; nothing here depends on it. */
void kputs(const char *s)
{
    (void)s;
}

void kputdec(unsigned long v)
{
    (void)v;
}

uctx_t threads[NTHREADS];
v2_caps_t caps;
uint8_t qube_of[NTHREADS];
int cur;
uint64_t u_sp[NTHREADS];

/* Every frame SPAWN submits to teardown, per tid. */
static unsigned long teardown_seen[NTHREADS][V2_VPN_SLOTS + V2_CAP_SLOTS];
static int teardown_n[NTHREADS];

void frame_teardown_owned(unsigned long t, unsigned long f)
{
    if (t < (unsigned long)NTHREADS && teardown_n[t] < (int)(V2_VPN_SLOTS + V2_CAP_SLOTS))
        teardown_seen[t][teardown_n[t]++] = f;
}
unsigned long build_child_vspace(unsigned long parent, unsigned long child)
{
    (void)parent;
    (void)child;
    return 0x1000UL; /* non-zero satp: the load proceeds */
}
int initrd_lookup(uint32_t idx, const uint8_t **out_ptr, uint32_t *out_size)
{
    static const uint8_t d[1] = {0};
    (void)idx;
    *out_ptr = d;
    *out_size = 1;
    return 0;
}
int v2_elf_load(const uint8_t *a, size_t b, v2_caps_t *c, unsigned long d, uint64_t *e, uint64_t *f)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)f;
    *e = 0x80800010UL; /* entry != 0 so SPAWN reports success */
    return V2_OK;
}
/* SPAWN always loads through the sliding loader - for a native image the
 * base is 0, which is exactly the in-place behaviour. A nonzero base here
 * would mean a native compartment was slid above the frame window, so this
 * stub asserts it (the Linux case never runs in this test). */
int v2_elf_load_at(const uint8_t *a, size_t b, v2_caps_t *c, unsigned long d,
                   uint64_t base, uint64_t *e, uint64_t *f)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)f;
    if (base != 0) {
        printf("test_spawn_reuse: native SPAWN must not slide the image\n");
        exit(2);
    }
    *e = 0x80800010UL;
    return V2_OK;
}

/* Reached only by LINUX_SPAWN, which this test does not issue. It exists so
 * the linker resolves syscall_proc.c's reference; aborting keeps a future
 * Linux case from silently passing without a real startup stack. */

int linux_abi_prepare_startup(int tid, const uint8_t *elf, uint32_t elf_size,
                              const char *prog, uint64_t image_base)
{
    (void)tid;
    (void)elf;
    (void)elf_size;
    (void)prog;
    (void)image_base;
    printf("test_spawn_reuse: LINUX_SPAWN is not part of this test\n");
    exit(2);
}
void v2_cow_write_protect(unsigned long a, unsigned long b)
{
    (void)a;
    (void)b;
}
void v2_pte_install(unsigned long t, unsigned long vpn, unsigned long frame, unsigned long rights)
{
    (void)t;
    (void)vpn;
    (void)frame;
    (void)rights;
}
void v2_pte_sync(unsigned long t)
{
    (void)t;
}
void v2_sfence_all(void)
{
}

/* Was frame `f` submitted for teardown by tid `t`? */
static int teardown_saw(unsigned long t, unsigned long f)
{
    int i;
    for (i = 0; i < teardown_n[t]; i++)
        if (teardown_seen[t][i] == f)
            return 1;
    return 0;
}

static void reset_state(void)
{
    int t, i;
    for (t = 0; t < NTHREADS; t++)
    {
        threads[t].state = T_PARKED;
        qube_of[t] = 0;
        u_sp[t] = 0x81000000UL + (uint64_t)t * 0x1000UL;
        teardown_n[t] = 0;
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
    /* A T_DEAD slot 5 whose past life named a mapped frame (43) AND a frame
     * held only by a non-root cap (42). Both must be reclaimed on reuse. */
    reset_state();
    threads[5].state = T_DEAD;
    caps.vm[5][1].valid = 1;
    caps.vm[5][1].vpn = 1;
    caps.vm[5][1].frame = 43;
    caps.vm[5][1].rights = V2_RIGHT_RW;
    caps.caps[5][0].valid = 1;
    caps.caps[5][0].obj = 42;
    caps.caps[5][0].rights = V2_RIGHT_RW;
    caps.caps[5][0].root = 0;
    CHECK(syscall_proc_invoke(V2_INV_SPAWN, 0, 0, 0) == 5);
    CHECK(teardown_saw(5, 42)); /* cap-only frame: the K7 fix */
    CHECK(teardown_saw(5, 43)); /* mapped frame */
    /* The reused slot's references are gone (SPAWN wiped them). */
    CHECK(!caps.caps[5][0].valid);

    /* K10: ELF_MAP returns a user VA. A narrowing (int) cast sign-extends
     * 0x80800010 into the high half; the caller then jumps unmapped. */
    reset_state();
    {
        long e = syscall_proc_invoke(V2_INV_ELF_MAP, 0, 0, 0);
        CHECK((unsigned long)e == 0x80800010UL);
    }

    /* Roots are allocator authority, not ownership: a root cap must NOT be
     * submitted to teardown (mirrors v2_revoke / frame_teardown_owned). */
    reset_state();
    threads[5].state = T_DEAD;
    caps.caps[5][0].valid = 1;
    caps.caps[5][0].obj = 7;
    caps.caps[5][0].rights = V2_RIGHT_RW;
    caps.caps[5][0].root = 1;
    CHECK(syscall_proc_invoke(V2_INV_SPAWN, 0, 0, 0) == 5);
    CHECK(!teardown_saw(5, 7));

    printf("PASS: test_spawn_reuse\n");
    return 0;
}
