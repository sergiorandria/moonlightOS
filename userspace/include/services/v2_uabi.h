/* v2_uabi.h - the V2 user ABI, mirrored once.
 *
 * Before this header every freestanding compartment carried its own copy of
 * the same ~70 lines: inline-asm ecall stubs, the V2_* syscall numbers, the
 * V2_INV_* sub-ops, the frame-window base 0x80800000 and the v2_dma_desc_t
 * layout. Ten copies of an ABI means ten chances for one to drift from
 * kernel/kinternal.h (a wrong ecall number does not fail to build: it
 * executes a different syscall). The numbers below are the single userspace
 * mirror; tests/test_abi_sync.c static-asserts them against the kernel's.
 *
 * Static inline, not a library: each compartment is linked with -nostdlib
 * and its own start.S, so there is no libc/CRT to depend on. Every wrapper
 * inlines to exactly the ecall sequence the hand-written copies emitted, so
 * the generated code is unchanged and nothing new needs linking.
 *
 * Host builds (the host test suites compile some of these TUs with gcc) get
 * the same signatures with no-op/-1 bodies, so the ABI can be exercised on a
 * workstation without a RISC-V target.
 */
#ifndef V2_UABI_H
#define V2_UABI_H

#include <stdint.h>

/* ---- Syscall numbers (a7): mirror kernel/kinternal.h ------------------- */
#ifndef V2_YIELD
#define V2_YIELD 0
#endif
#ifndef V2_PUTC
#define V2_PUTC 1
#endif
#ifndef V2_PARK
#define V2_PARK 2
#endif
#ifndef V2_SEND
#define V2_SEND 3
#endif
#ifndef V2_RECV
#define V2_RECV 4
#endif
#ifndef V2_NOTIFY
#define V2_NOTIFY 5
#endif
#ifndef V2_WAIT
#define V2_WAIT 6
#endif
#ifndef V2_INVOKE
#define V2_INVOKE 7
#endif
#ifndef V2_ASEND
#define V2_ASEND 8
#endif
#ifndef V2_POWER
#define V2_POWER 9
#endif

/* ---- INVOKE sub-ops (a0): mirror kernel/kinternal.h -------------------- */
#ifndef V2_INV_MINT
#define V2_INV_MINT 1
#endif
#ifndef V2_INV_GRANT
#define V2_INV_GRANT 2
#endif
#ifndef V2_GRANT_ANY
/* GRANT dst sentinel: the kernel picks the first free slot in the receiver's
 * table and returns its index. Pinned slots alias the receiver's ELF page
 * caps once its image grows, so payload handoffs use this. */
#define V2_GRANT_ANY 0xFFFFU
#endif
#ifndef V2_INV_MAP
#define V2_INV_MAP 3
#endif
#ifndef V2_INV_UNMAP
#define V2_INV_UNMAP 4
#endif
#ifndef V2_INV_REVOKE
#define V2_INV_REVOKE 5
#endif
#ifndef V2_INV_PT_ALLOC
#define V2_INV_PT_ALLOC 6
#endif
#ifndef V2_INV_SPAWN
#define V2_INV_SPAWN 9 /* (initrd index): spawn an ELF; a1 = child tid */
#endif
#ifndef V2_INV_WRITE
#define V2_INV_WRITE 12
#endif
#ifndef V2_INV_READ
#define V2_INV_READ 13
#endif
#ifndef V2_INV_DMA_SUBMIT
#define V2_INV_DMA_SUBMIT 17
#endif
#ifndef V2_INV_SYSINFO
#define V2_INV_SYSINFO 18
#endif
#ifndef V2_INV_PT_FREE
#define V2_INV_PT_FREE 19
#endif
#ifndef V2_INV_SELF
#define V2_INV_SELF 21 /* (): the caller's own tid (also its RECV endpoint) */
#endif
#ifndef V2_INV_TIMEBASE
#define V2_INV_TIMEBASE 22 /* (): rdtime Hz (DTB-derived in kernel) */
#endif
#ifndef V2_INV_KLOG
#define V2_INV_KLOG 23 /* (buf, cap bytes mul of 8): kernel log ring drain */
#endif

/* ---- Per-thread frame window -------------------------------------------
 * vpn N maps VA BASE + N*4096 (kernel/ipc.h, kernel/vm.c). Kernel-validated:
 * SEND/RECV/INVOKE reject any buffer outside [BASE, END). */
#define ML_U_FRAME_BASE 0x80800000UL
#define ML_U_FRAME_END 0x82000000UL
#define ML_U_FRAME_VA(vpn) (ML_U_FRAME_BASE + (unsigned long)(vpn) * 4096UL)

/* ---- DMA descriptor: mirror kernel/dma_window.h v2_dma_desc ----------- */
#define V2_DMA_DIR_TO_DEV 0u
#define V2_DMA_DIR_FROM_DEV 1u
/* a3 of V2_INV_DMA_SUBMIT packs the ring vpn in the low 16 bits and the
 * transport's l1 index above bit 16 (kernel/dma_window.h). */
#define V2_DMA_A3_VPN1_SHIFT 16

typedef struct
{
    uint32_t vpn; /* ring frame vpn (the caller's own mapping) */
    uint32_t off; /* byte offset inside that frame */
    uint32_t len; /* byte count */
    uint32_t dir; /* V2_DMA_DIR_* */
} v2_dma_desc_t;

#if defined(__riscv)

static inline long u_ecall3(long sys, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2)
                 : "r"(r_a7)
                 : "memory");
    return r_a0;
}

static inline long u_ecall4(long sys, long a0, long a1, long a2, long a3)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3)
                 : "r"(r_a7)
                 : "memory");
    return r_a0;
}

#else /* host build: same signatures, no target to trap to */

static inline long u_ecall3(long sys, long a0, long a1, long a2)
{
    (void)sys;
    (void)a0;
    (void)a1;
    (void)a2;
    return -1;
}

static inline long u_ecall4(long sys, long a0, long a1, long a2, long a3)
{
    (void)sys;
    (void)a0;
    (void)a1;
    (void)a2;
    (void)a3;
    return -1;
}

#endif /* __riscv */

/* ---- Thin wrappers over the raw ecalls -------------------------------- */

static inline void u_putc(char c)
{
    u_ecall3(V2_PUTC, (long)(unsigned char)c, 0, 0);
}

static inline void u_puts(const char *s)
{
    while (*s) /* bound: NUL-terminated rodata literal */
        u_putc(*s++);
}

static inline long u_send(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_SEND, (long)ep, (long)p, (long)n);
}

/* RECV returns words-written in a0, kernel-stamped sender in a1, sender qube
 * in a2, truncation flag in a3 (explicit, never silent). Any of the three
 * out-pointers may be NULL when the caller only needs the word count. */
static inline long u_recv(unsigned long ep, uint64_t *buf, unsigned long cap,
                          unsigned long *sender, unsigned long *qube,
                          unsigned long *ovf)
{
    register long r_a0 asm("a0") = (long)ep;
    register long r_a1 asm("a1") = (long)buf;
    register long r_a2 asm("a2") = (long)cap;
    register long r_a3 asm("a3") = 0;
#if defined(__riscv)
    register long r_a7 asm("a7") = V2_RECV;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3)
                 : "r"(r_a7)
                 : "memory");
#else
    (void)r_a0;
    (void)r_a1;
    (void)r_a2;
    (void)r_a3;
    r_a0 = -1;
    r_a1 = 0;
    r_a2 = 0;
    r_a3 = 0;
#endif
    if (sender)
        *sender = (unsigned long)r_a1;
    if (qube)
        *qube = (unsigned long)r_a2;
    if (ovf)
        *ovf = (unsigned long)r_a3;
    return r_a0;
}

static inline long u_invoke(long op, long a1, long a2, long a3)
{
    return u_ecall4(V2_INVOKE, op, a1, a2, a3);
}

/* Fire-and-forget IPC: queue or hand off, never block. Returns 0 on success
 * or a negative error (including queue overflow). Used for push traffic
 * (input events) where the sender must not stall on a busy receiver. */
static inline long u_asend(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_ASEND, (long)ep, (long)p, (long)n);
}

/* The caller's own tid: the only endpoint its RECV accepts. */
static inline long u_self(void)
{
    return u_invoke(V2_INV_SELF, 0, 0, 0);
}

/* rdtime frequency in Hz from the DTB (kernel/timebase.c). Callers with
 * rdtime deadlines cache this once at bind and scale their budgets
 * (2 s = 2 * u_tick_hz()) instead of hardcoding QEMU's 10 MHz. */
static inline long u_tick_hz(void)
{
    return u_invoke(V2_INV_TIMEBASE, 0, 0, 0);
}

/* Cached rdtime Hz (one INVOKE per compartment; per-TU static as every
 * compartment is a single TU or links the header once). Falls back to
 * QEMU virt's 10 MHz when the kernel cannot answer (host-sim). Deadline
 * budgets are written as seconds * u_tick_hz_cached(). */
static inline uint64_t u_tick_hz_cached(void)
{
    static uint64_t hz;
    if (hz == 0)
    {
        long r = u_tick_hz();
        hz = r > 0 ? (uint64_t)r : 10000000UL;
    }
    return hz;
}

/* Zero-argument syscalls still pass a0-a2 = 0, exactly like the hand-written
 * stubs they replace: the trap entry samples all four argument registers and
 * an unused register must not carry whatever the caller happened to leave. */
static inline long u_yield(void)
{
    return u_ecall3(V2_YIELD, 0, 0, 0);
}

static inline long u_wait(void)
{
    return u_ecall3(V2_WAIT, 0, 0, 0);
}

/* PARK never returns: the kernel parks the thread and the loop re-parks so a
 * spurious wake cannot fall through into the caller. */
static inline void u_park(void)
{
    u_ecall3(V2_PARK, 0, 0, 0);
    for (;;) /* bound: inf - parked, never rescheduled */
        u_ecall3(V2_PARK, 0, 0, 0);
}

/* Terminate this thread (PARK a0==1): the slot becomes T_DEAD and the next
 * SPAWN/FORK/QCREATE may reuse it. Never returns. */
static inline void u_exit(void)
{
    u_ecall3(V2_PARK, 1, 0, 0);
    for (;;) /* bound: inf - dead, never rescheduled */
        u_ecall3(V2_PARK, 1, 0, 0);
}

static inline void u_reply(unsigned long dst, long v)
{
    uint64_t resp[1];
    resp[0] = (uint64_t)v;
    u_send(dst, resp, 1);
}

#endif /* V2_UABI_H */
