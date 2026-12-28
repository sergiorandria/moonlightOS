/*
 * lin_abi_stack.h - Linux image base, initial stack layout and startup builder.
 *
 * Verbatim split from linux_abi.h; included only by linux_abi.h in
 * each including single-TU build. Not standalone: depends on the
 * Linux ABI constants and types defined by earlier unity headers.
 */
#ifndef V2_LIN_ABI_STACK_H
#define V2_LIN_ABI_STACK_H

/* Where a Linux image is placed in the child's address space. A native rv64
 * toolchain links user programs with the medlow code model, which can only
 * name addresses below 2 GiB; this kernel's window starts at V2_U_END, which
 * is above that. So a Linux image is slid to this base and its own
 * position-independent relocations (static PIE) do the rest - an ET_EXEC
 * image cannot be slid and is refused by the loader. linux_abi.c
 * static-asserts that this IS V2_U_END, because a base the loader and the
 * brk/range helpers disagree about would produce mappings nobody can reach. */
#define LINUX_IMAGE_BASE 0x80800000UL

/* Pages of the image window reserved for the Linux stack, at the TOP of the
 * window (vpn V2_VPN_SLOTS - LIN_STACK_PAGES .. V2_VPN_SLOTS).
 *
 * A native compartment is entered with sp at its one wired stack page and
 * never needs more. A libc is not: musl's __init_tls/TCB setup alone touches
 * ~7.7 KiB BELOW the initial sp, so a 4 KiB stack turns startup into a store
 * fault that kills the process before main() - with no libc-side symptom
 * (the kernel's fault line is the only evidence). Four pages = 16 KiB leaves
 * the startup cost and an ordinary program's frames. It cannot be larger by
 * preference: the window is a hard budget (V2_VPN_SLOTS pages shared by the
 * image, the heap and this stack), and brk refuses to take a mapped page. */
#define LIN_STACK_PAGES 4UL

/* ---- the Linux initial stack (what a libc's _start expects) -------------
 * Linux starts a process with one meaningful register: sp. The memory it
 * points at is
 *
 *     argc
 *     argv[0..argc-1], NULL
 *     envp[0..n-1], NULL
 *     { a_type, a_val } ... AT_NULL
 *
 * musl and glibc read argc/argv, then scan auxv for AT_PHDR/AT_PHNUM/
 * AT_PHENT to locate PT_TLS and set up thread-local storage. Without those
 * three a statically linked program dies before main() - which is why the
 * layout is part of the ABI surface and is pinned by tests/test_linux_abi.c
 * rather than left to whichever C code happens to run first.
 *
 * The builder is pure: it fills a kernel buffer, and the kernel copies the
 * used bytes into the child's stack page with one bounded byte copy (the
 * child's stack is a U page, so it can only be written under its own satp).
 */
#define LIN_AT_NULL 0
#define LIN_AT_PHDR 3
#define LIN_AT_PHENT 4
#define LIN_AT_PHNUM 5
#define LIN_AT_PAGESZ 6
#define LIN_AT_ENTRY 9
#define LIN_AT_UID 11
#define LIN_AT_EUID 12
#define LIN_AT_GID 13
#define LIN_AT_EGID 14
#define LIN_AT_CLKTCK 17
#define LIN_AT_SECURE 23
#define LIN_AT_EXECFN 31

/* AT_HWCAP is deliberately absent: 0 would claim "no extensions", and a
 * fabricated nonzero set would claim ones this kernel does not guarantee. */
#define LIN_AUXV_PAIRS 13 /* phdr, phent, phnum, pagesz, entry, uid, euid, gid, egid, clktck, secure, execfn, null */
#define LIN_STACK_ALIGN 16UL
/* A program name this long is longer than any initrd entry name; longer
 * names are truncated instead of overflowing the builder's buffer. */
#define LIN_PROG_NAME_MAX 32
#define LIN_STARTUP_BUF (LIN_PROG_NAME_MAX + LIN_AUXV_PAIRS * 16UL + 8UL + 8UL + 8UL + 8UL + 16UL)

typedef struct {
    uint64_t phdr; /* 0 = no AT_PHDR (no PT_LOAD covers the phdr table) */
    uint64_t phent;
    uint64_t phnum;
    uint64_t entry;
} lin_startup_t;

/* Write u64 at byte offset `off` of the buffer; `limit` keeps every store
 * inside the caller's array (the builder must not be able to overflow the
 * kernel buffer even if a size constant is edited badly). */
static inline void lin_st_put64(uint8_t *buf, unsigned long off, uint64_t v, unsigned long limit)
{
    unsigned long i;
    if (off > limit || limit - off < 8)
        return;
    for (i = 0; i < 8; i++) /* bound: one word */
        buf[off + i] = (uint8_t)(v >> (8u * i));
}

/* Build the initial stack in `buf` (>= LIN_STARTUP_BUF bytes) for a process
 * whose stack top is `sp_top`, and return the sp to enter with (0 on any
 * inconsistency: a builder that cannot place the frame must not hand back a
 * pointer into half-written memory).
 *
 * `prog` becomes argv[0] and AT_EXECFN. There is no environment: this kernel
 * has no environ to inherit, and inventing one would be a lie the program
 * then acts on. */
static inline uint64_t lin_build_startup_stack(uint8_t *buf, unsigned long size, uint64_t sp_top,
                                               const char *prog, const lin_startup_t *in)
{
    unsigned long off, n, i, aux;
    uint64_t argv0, a[LIN_AUXV_PAIRS][2];

    if (!buf || !prog || !in || size < LIN_STARTUP_BUF || sp_top < size)
        return 0;
    /* Address of byte `o` in the buffer, given the buffer ends at sp_top. */
#define LIN_ST_VA(o) (sp_top - (size - (unsigned long)(o)))

    off = size;
    /* argv[0] string at the very top, NUL-terminated and truncated. */
    for (n = 0; prog[n] && n < LIN_PROG_NAME_MAX - 1UL; n++)
        ;
    off -= n + 1;
    for (i = 0; i < n; i++) /* bound: LIN_PROG_NAME_MAX */
        buf[off + i] = (uint8_t)prog[i];
    buf[off + n] = 0;
    argv0 = LIN_ST_VA(off);

    /* 16-byte alignment from here down: auxv pairs (16 B), envp NULL (8 B)
     * and argv (16 B) add up to a multiple of 16, so aligning once keeps sp
     * 16-byte aligned, which the riscv ABI requires at _start. */
    off &= ~(LIN_STACK_ALIGN - 1UL);

    aux = 0;
    if (in->phdr != 0)
    {
        a[aux][0] = LIN_AT_PHDR;
        a[aux][1] = in->phdr;
        aux++;
        a[aux][0] = LIN_AT_PHENT;
        a[aux][1] = in->phent;
        aux++;
        a[aux][0] = LIN_AT_PHNUM;
        a[aux][1] = in->phnum;
        aux++;
    }
    a[aux][0] = LIN_AT_PAGESZ;
    a[aux][1] = 4096;
    aux++;
    a[aux][0] = LIN_AT_ENTRY;
    a[aux][1] = in->entry;
    aux++;
    a[aux][0] = LIN_AT_UID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_EUID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_GID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_EGID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_CLKTCK;
    a[aux][1] = 100; /* USER_HZ: libc times() convention, not kernel tick */
    aux++;
    a[aux][0] = LIN_AT_SECURE;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_EXECFN;
    a[aux][1] = argv0;
    aux++;
    a[aux][0] = LIN_AT_NULL;
    a[aux][1] = 0;
    aux++;

    off -= aux * 16UL;
    for (i = 0; i < aux; i++) /* bound: LIN_AUXV_PAIRS */
    {
        lin_st_put64(buf, off + i * 16UL, a[i][0], size);
        lin_st_put64(buf, off + i * 16UL + 8UL, a[i][1], size);
    }

    off -= 8; /* envp terminator: NULL */
    lin_st_put64(buf, off, 0, size);

    off -= 16; /* argv: { argv0, NULL } */
    lin_st_put64(buf, off, argv0, size);
    lin_st_put64(buf, off + 8, 0, size);

    off -= 8; /* argc */
    lin_st_put64(buf, off, 1, size);

    /* Not reachable with the constants above, but a builder that returned a
     * pointer outside its own buffer would be the worst kind of quiet bug. */
    if ((off & (LIN_STACK_ALIGN - 1UL)) != 0 || off == 0)
        return 0;
    return LIN_ST_VA(off);
#undef LIN_ST_VA
}

/* Bytes the builder actually used, for the kernel's copy. Counting from sp
 * up to sp_top is exact and needs no second pass over the layout. */
static inline unsigned long lin_startup_used(uint64_t sp_top, uint64_t sp)
{
    if (sp == 0 || sp > sp_top)
        return 0;
    return (unsigned long)(sp_top - sp);
}

#endif /* V2_LIN_ABI_STACK_H */
