/* kernel/linux_abi.c - stage-1 Linux ABI personality (the translator).
 *
 * The mechanism is one hook in the ecall `default` arm (kernel/syscall.c):
 * a thread tagged LINUX_PERSONALITY hands its foreign a7 here instead of
 * having it silently skipped. Nothing else in the kernel knows Linux exists,
 * which is the property that keeps this a *personality* rather than a second
 * ABI woven through the syscall plane.
 *
 * Two groups of numbers are translated, and the split is the interesting
 * part. The first is what a program calls itself: console write, exit, brk,
 * and the identity calls. The second is the *startup shim* - set_tid_address,
 * set_robust_list, rt_sigaction, rt_sigprocmask, uname, mprotect - which is
 * what libc issues before main() runs. Without those a statically linked
 * binary dies silently before printing a byte, which is why every compat
 * layer (Starnix included) answers them first: they are not features, they
 * are the price of admission. A third, small group is the descriptor table
 * (openat/read/write/close/getcwd): its namespace is two character devices,
 * because a Linux thread holds no channel to the VFS server yet. Everything
 * else returns -ENOSYS.
 * A microkernel's answer to "run Linux programs" is not to reimplement Linux
 * in the kernel; it is to keep the boundary thin and move the rest out.
 * stage 2 (documented in docs/ARCHITECTURE.md) is the Starnix shape: this
 * table moves behind a userspace server and the kernel keeps only the trap
 * delivery - which is why dispatch, argument validation and the error
 * convention already live in kernel/linux_abi.h, where a server can reuse
 * them unchanged.
 *
 * Fail-closed rules, all pinned by tests/test_linux_abi.c:
 *   - only fd 1/2 write; any other fd is -EBADF (no VFS is reachable here)
 *   - a write is capped at LINUX_WRITE_MAX bytes and reports a short count
 *     (legal on Linux) rather than an unbounded kernel copy
 *   - a user buffer must pass v2_send_range_ok before a byte is read
 *   - brk can never hand back an address that has no mapping behind it
 */
#include <stdint.h>

#include "elf.h" /* v2_elf_phdr_va: AT_PHDR needs the phdrs' VA */
#include "ipc.h"
#include "kinternal.h"
#include "klog.h"
#include "linux_abi.h"
#include "stack_layout.h" /* vm_ustack_lo/hi: where the child's stack window is */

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
 * flags), and the range must live in this thread's user window.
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
    if (ua < V2_U_END)
        return 0;
    if (ua + n < ua)
        return 0; /* wrapped */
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

/* ---- stage-1 descriptors ---------------------------------------------- *
 * A descriptor is one byte naming what it refers to (LIN_FD_*). Two devices
 * are real, because they are what a program opens when it only needs a sink
 * or a source; everything else in the namespace is -ENOENT rather than
 * -ENOSYS, so a program's "missing file" path is exercised instead of its
 * "kernel too old" path.
 *
 * The table lives here rather than in uctx_t on purpose: it is personality
 * state, not a trap-frame field, and trap.S only constrains the frame. The
 * spawn path resets it in linux_abi_prepare_startup(), so a reused slot
 * never inherits descriptors from the program that ran before it. */
static unsigned char lin_fd[NTHREADS][LIN_FD_MAX];

/* Copy a user path into a bounded kernel buffer. Returns its length, or -1
 * when the string is unterminated, too long, or unreadable. One byte per
 * validation because the length is not known until the terminator is found;
 * LIN_PATH_MAX caps the work at 64 range checks. */
static int lin_copy_path(int tid, uint64_t uptr, char *dst)
{
    unsigned i;
    for (i = 0; i < (unsigned)LIN_PATH_MAX; i++) /* bound: LIN_PATH_MAX */
    {
        if (!lin_range_ok(tid, (uintptr_t)(uptr + i), 1, V2_RIGHT_R))
            return -1;
        u_read_bytes(&dst[i], (uintptr_t)(uptr + i), 1);
        if (dst[i] == '\0')
            return (int)i;
    }
    return -1;
}

/* openat(dirfd, path, flags, mode): resolve the two stage-1 devices.
 * AT_FDCWD is the only directory descriptor - a real one would need a
 * filesystem - and the flags are accepted as-is because both nodes are
 * read/write character devices with nothing to create. */
static int64_t lin_openat(int tid, uint64_t dirfd, uint64_t upath)
{
    char path[LIN_PATH_MAX];
    int dev, fd;

    if ((int64_t)dirfd != LIN_AT_FDCWD)
        return lin_abi_err(LIN_EBADF);
    if (lin_copy_path(tid, upath, path) < 0)
        return lin_abi_err(LIN_ENOENT);
    dev = lin_abi_dev_of(path);
    if (dev == LIN_FD_FREE)
        return lin_abi_err(LIN_ENOENT);
    for (fd = LIN_STDIO_MAX; fd < LIN_FD_MAX; fd++) /* bound: LIN_FD_MAX */
    {
        if (lin_fd[tid][fd] == LIN_FD_FREE)
        {
            lin_fd[tid][fd] = (unsigned char)dev;
            return fd;
        }
    }
    return lin_abi_err(LIN_EMFILE);
}

/* close(fd): any open descriptor, including 0..2. Closing stdout and then
 * writing is -EBADF, which is exactly what a program that closes it expects. */
static int64_t lin_close(int tid, uint64_t fd)
{
    if (fd >= (uint64_t)LIN_FD_MAX || lin_fd[tid][fd] == LIN_FD_FREE)
        return lin_abi_err(LIN_EBADF);
    lin_fd[tid][fd] = LIN_FD_FREE;
    return 0;
}

/* read(fd, buf, count). /dev/zero is Linux's: an endless source of zeros,
 * capped per call like every other copy in this translator (a short read is
 * legal). /dev/null is at EOF. Stdin is at EOF too - stage 1 gives a Linux
 * program no input channel - and stdout/stderr are write-only. */
static int64_t lin_read(int tid, uint64_t fd, uint64_t ubuf, uint64_t len)
{
    static const char zeros[64] = {0};
    unsigned n, off;

    if (fd >= (uint64_t)LIN_FD_MAX || lin_fd[tid][fd] == LIN_FD_FREE)
        return lin_abi_err(LIN_EBADF);
    n = lin_abi_write_len(len);
    if (n == 0)
        return 0;
    if (!lin_range_ok(tid, (uintptr_t)ubuf, (unsigned long)n, V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    switch (lin_fd[tid][fd])
    {
    case LIN_FD_ZERO:
        for (off = 0; off < n; off += (unsigned)sizeof(zeros))
        {
            unsigned chunk = n - off;
            if (chunk > (unsigned)sizeof(zeros))
                chunk = (unsigned)sizeof(zeros);
            u_write_bytes(zeros, (uintptr_t)ubuf + off, chunk);
        }
        return (int64_t)n;
    case LIN_FD_NULL:
    case LIN_FD_STDIO:
        return (fd == 0) ? 0 : lin_abi_err(LIN_EBADF);
    default:
        return lin_abi_err(LIN_EBADF);
    }
}

/* getcwd(buf, size): the personality's namespace has one directory and it is
 * the root, so the answer is constant. Linux returns the length including the
 * NUL, and ERANGE when the caller's buffer cannot hold that. */
static int64_t lin_getcwd(int tid, uint64_t ubuf, uint64_t size)
{
    static const char root[2] = {'/', '\0'};

    if (size < 2)
        return lin_abi_err(LIN_ERANGE);
    if (!lin_range_ok(tid, (uintptr_t)ubuf, 2, V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    u_write_bytes(root, (uintptr_t)ubuf, 2);
    return 2;
}

/* write(fd, buf, count): print to the polled console.
 * sbi_putchar is the same sink V2_PUTC uses, so a Linux program's stdout and
 * a native compartment's markers land in one stream (and one log). */
static int64_t lin_write(int tid, uint64_t fd, uint64_t ubuf, uint64_t len)
{
    char kb[64];
    unsigned int n, off = 0, chunk;
    unsigned char kind;

    if (fd >= (uint64_t)LIN_FD_MAX)
        return lin_abi_err(LIN_EBADF);
    kind = lin_fd[tid][fd];
    if (kind == LIN_FD_FREE)
        return lin_abi_err(LIN_EBADF);
    n = lin_abi_write_len(len);
    if (n == 0)
        return 0;
    /* A device sink consumes the bytes without reading them, so writing to
     * /dev/null never touches a caller buffer; stdio has to be readable
     * memory before a single byte is printed. */
    if (kind != LIN_FD_STDIO)
        return (int64_t)n;
    if (!lin_abi_write_fd_ok(fd))
        return lin_abi_err(LIN_EBADF);
    /* Validate the WHOLE range once, before the first byte is read: text
     * (RX) is readable, a bad pointer is refused, and a wear-through of the
     * user window cannot be squeezed past a page boundary. */
    if (!lin_range_ok(tid, (uintptr_t)ubuf, (unsigned long)n, V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    while (off < n) /* bound: n <= LINUX_WRITE_MAX */
    {
        chunk = n - off;
        if (chunk > (unsigned int)sizeof(kb))
            chunk = (unsigned int)sizeof(kb);
        u_read_bytes(kb, (uintptr_t)ubuf + off, (unsigned long)chunk);
        for (unsigned int i = 0; i < chunk; i++) /* bound: chunk */
            sbi_putchar(kb[i]);
        off += chunk;
    }
    return (int64_t)n;
}

/* writev(fd, iov, iovcnt) - what stdio flushes with.
 *
 * Per-iovec work goes through lin_write, so there is ONE copy-out path with
 * one SUM window and one range check per buffer; this function only owns the
 * array itself (copied into a fixed kernel buffer, so a caller cannot make
 * the kernel walk arbitrary memory) and Linux's partial-write accounting: if
 * a later iovec fails after earlier bytes went out, the count written is
 * returned rather than an error, which is exactly what Linux does. */
static int64_t lin_writev(int tid, uint64_t fd, uint64_t uiov, uint64_t iovcnt)
{
    struct
    {
        uint64_t base;
        uint64_t len;
    } iov[LIN_IOV_MAX];
    int64_t total = 0;

    if (!lin_abi_write_fd_ok(fd))
        return lin_abi_err(LIN_EBADF);
    if (!lin_abi_iovcnt_ok(iovcnt))
        return lin_abi_err(LIN_EINVAL);
    if (iovcnt == 0)
        return 0;
    if (!lin_range_ok(tid, (uintptr_t)uiov, (unsigned long)iovcnt * sizeof(iov[0]), V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    u_read_bytes(iov, (uintptr_t)uiov, (unsigned long)iovcnt * sizeof(iov[0]));
    for (uint64_t i = 0; i < iovcnt; i++) /* bound: LIN_IOV_MAX (checked above) */
    {
        int64_t n = lin_write(tid, fd, iov[i].base, iov[i].len);
        if (n < 0)
            return total > 0 ? total : n; /* short write after partial output */
        total += n;
    }
    return total;
}

/* uname(buf): all six 65-byte fields, in Linux's order. The buffer must be
 * writable in the caller's window (caps model, not the PTE) and big enough
 * for the whole struct: Linux has no short utsname, so a 100-byte buffer is
 * -EINVAL rather than a partial fill. */
static int64_t lin_uname(int tid, uint64_t ubuf, uint64_t len)
{
    char uts[LIN_UTS_BYTES];
    static const char *const fields[LIN_UTS_FIELDS] = {LIN_UTS_SYSNAME, LIN_UTS_NODENAME, LIN_UTS_RELEASE,
                                                       LIN_UTS_VERSION, LIN_UTS_MACHINE, LIN_UTS_DOMAIN};
    if (!lin_abi_utsname_len_ok((unsigned long)len))
        return lin_abi_err(LIN_EINVAL);
    if (!lin_range_ok(tid, (uintptr_t)ubuf, (unsigned long)LIN_UTS_BYTES, V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    for (int f = 0; f < LIN_UTS_FIELDS; f++) /* bound: LIN_UTS_FIELDS */
    {
        char *dst = uts + f * LIN_UTS_FIELD_LEN;
        const char *src = fields[f];
        int i = 0;
        while (src[i] && i < LIN_UTS_FIELD_LEN - 1) /* bound: one field */
        {
            dst[i] = src[i];
            i++;
        }
        while (i < LIN_UTS_FIELD_LEN) /* bound: one field */
            dst[i++] = 0;
    }
    u_write_bytes(uts, (uintptr_t)ubuf, (unsigned long)LIN_UTS_BYTES);
    return 0;
}

/* rt_sigaction(sig, act, old, sigsetsize). Only SIG_DFL/SIG_IGN succeed (see
 * lin_abi_sigaction_ok). Nothing tracks an installed action, so asking for the
 * old one is -ENOSYS instead of a buffer of stale bytes. */
static int64_t lin_sigaction(int tid, uint64_t sig, uint64_t act, uint64_t old)
{
    uint64_t sa[4]; /* struct sigaction: handler, flags, restorer, mask */
    (void)sig;      /* every signal is in the same state: none is ever raised */
    if (act == 0)
        return old == 0 ? 0 : lin_abi_err(LIN_ENOSYS);
    if (!lin_range_ok(tid, (uintptr_t)act, sizeof(sa), V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    u_read_bytes(sa, (uintptr_t)act, sizeof(sa));
    return lin_abi_sigaction_ok(sa[0]) ? 0 : lin_abi_err(LIN_ENOSYS);
}

/* mprotect(addr, len, prot): the range must be mapped and page-aligned, and
 * that is the whole contract stage 1 can keep. Protection is NOT enforced -
 * it does not have to be: what a thread may touch is decided by the caps
 * model before any access, not by PTE flags, so there is no protection state
 * for mprotect to change. Accepting it lets a self-relocating binary (and a
 * RELRO pass) make progress; refusing it would break programs for no gain.
 * `prot` is validated only for the flags Linux defines. */
static int64_t lin_mprotect(int tid, uint64_t addr, uint64_t len, uint64_t prot)
{
    if (len == 0 || (addr & 4095UL) != 0)
        return lin_abi_err(LIN_EINVAL);
    if ((prot & ~(uint64_t)7) != 0) /* PROT_READ|WRITE|EXEC only */
        return lin_abi_err(LIN_EINVAL);
    if (!lin_range_ok(tid, (uintptr_t)addr, (unsigned long)len, 0))
        return lin_abi_err(LIN_ENOMEM);
    return 0;
}

/* clock_gettime/getres. `ticks` is rdtime(), which is the counter the
 * scheduler already uses, so MONOTONIC advances at the rate this kernel
 * believes time passes - there is no second notion of time to drift against.
 * REALTIME and CPU-time clocks are -ENOSYS (see lin_abi_clock_ok). */
static int64_t lin_clock(int tid, uint64_t id, uint64_t uts, int is_res, uint64_t now)
{
    uint64_t tv[2];
    if (!lin_abi_clock_ok(id))
        return lin_abi_err(LIN_ENOSYS);
    if (!lin_range_ok(tid, (uintptr_t)uts, sizeof(tv), V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    if (is_res)
    {
        uint64_t hz = v2_tick_hz();
        tv[0] = 0;
        tv[1] = hz != 0 ? 1000000000ULL / hz : LIN_CLOCK_RES_NS;
    }
    else
    {
        uint64_t hz = v2_tick_hz();
        tv[0] = lin_tv_sec_hz(now, hz);
        tv[1] = lin_tv_nsec_hz(now, hz);
    }
    u_copy_out((uintptr_t)uts, tv, sizeof(tv) / sizeof(tv[0]));
    return 0;
}

/* A number this personality does not translate is a *porting signal*, not
 * noise: it is the one line that tells you why a real binary stopped. Printed
 * once per distinct number (a program that loops on one must not flood the
 * log the user reads as dmesg). Numbers >= 512 share the last dedup bit: at
 * most one line for the whole high range, and the message still names it. */
#define LIN_UNKNOWN_TRACK 512u
static uint64_t lin_unknown_seen[LIN_UNKNOWN_TRACK / 64u];

static void lin_note_unknown(int tid, uint64_t nr)
{
    unsigned bit = (unsigned)(nr < LIN_UNKNOWN_TRACK ? nr : LIN_UNKNOWN_TRACK - 1u);
    uint64_t mask = 1UL << (bit & 63u);
    if (lin_unknown_seen[bit >> 6] & mask)
        return;
    lin_unknown_seen[bit >> 6] |= mask;
    kputs("LINUX: unimplemented syscall ");
    kputdec(nr);
    {
        const char *name = lin_abi_syscall_name(nr);
        if (name[0] != 0)
        {
            kputs(" (");
            kputs(name);
            kputs(")");
        }
    }
    {
        /* The arguments too: "mmap" with a 128 KiB length is a libc
         * allocator; ioctl with 0x5413 is the isatty probe. Without them the
         * reader has a number and no idea what the program lost. */
        uint64_t a0 = threads[tid].regs[10], a1 = threads[tid].regs[11], a2 = threads[tid].regs[12];
        if (a0 | a1 | a2)
        {
            kputs(" a0=");
            kputhex(a0);
            kputs(" a1=");
            kputhex(a1);
            kputs(" a2=");
            kputhex(a2);
        }
    }
    kputs(" (tid ");
    kputdec((unsigned long)tid);
    kputs(")\n");
}

/* Undo one page the kernel mapped for brk growth: drop the mapping, drop the
 * cap that names the frame, release the frame. Only ever called for pages this
 * translator allocated in the same call, so the cap is the one minted by
 * frame_alloc_slot (bounded scans, no shared frame can be hit). */
static void lin_unmap_page(unsigned long tid, unsigned long vpn)
{
    int m = v2_vm_find(&caps, tid, vpn);
    unsigned long frame;
    int s;
    if (m < 0)
        return;
    frame = caps.vm[tid][m].frame;
    for (s = 0; s < V2_CAP_SLOTS; s++) /* bound: one thread's cap table */
    {
        if (caps.caps[tid][s].valid && caps.caps[tid][s].obj == frame)
        {
            caps.caps[tid][s].valid = 0;
            break;
        }
    }
    (void)v2_unmap(&caps, tid, vpn);
    frame_release(frame);
}

/* brk: now a REAL heap. Growth maps fresh zeroed frames from the kernel pool
 * at the pages above the current break, into this thread's window, through the
 * same model path the ELF loader uses (frame_alloc_slot -> v2_map -> pte_sync),
 * so the caps model stays the only authority on what the thread can touch.
 *
 * Failure follows Linux, not a partial success: if any page cannot be mapped,
 * every page this call mapped is undone and the OLD break is returned, which is
 * how a caller learns the heap did not grow (it compares, it does not read
 * errno). A shrink only moves the break; the pages stay mapped, exactly as
 * Linux does (the pages are the same ones the program may still read). */
static int64_t lin_brk(int tid, uint64_t req)
{
    uctx_t *t = &threads[tid];
    unsigned long cur_brk = t->brk;
    /* The heap may not grow into the reserved stack region: that is the one
     * part of the window brk must never hand out, or a malloc would silently
     * steal the stack it is running on. */
    unsigned long hi = V2_U_END + ((unsigned long)V2_VPN_SLOTS - LIN_STACK_PAGES) * 4096UL;
    unsigned long target, first, last, p, done;

    if (req == 0)
        return (int64_t)cur_brk; /* query */
    target = lin_abi_brk(cur_brk, (unsigned long)req, hi);
    if (target == cur_brk)
    {
        /* Linux reports a refused grow by returning the old break, so the
         * program cannot tell WHY (and musl answers it by falling back to
         * mmap, which this personality does not translate - the failure
         * then surfaces as a bare malloc()==NULL). Say it once, in the log,
         * the way the unimplemented-syscall line does. */
        static int reported;
        if (!reported && req > cur_brk)
        {
            reported = 1;
            kputs("LINUX: brk refused req=");
            kputhex(req);
            kputs(" cur=");
            kputhex(cur_brk);
            kputs(" window_hi=");
            kputhex(hi);
            kputs("\n");
        }
        return (int64_t)cur_brk; /* unchanged, or refused beyond the window */
    }
    if (target < cur_brk)
    {
        t->brk = target; /* shrink: mappings stay (like Linux) */
        return (int64_t)target;
    }
    if (cur_brk < V2_U_END)
        return (int64_t)cur_brk; /* no writable segment: nothing to grow from */

    /* WINDOW indices, not absolute page numbers. v2_map/v2_vm_find and the
     * fault handler all speak (va - V2_U_END) >> 12; handing them 0x80803
     * records a mapping whose PTE installer (vpn >= V2_VPN_SLOTS) refuses
     * silently, so brk returns success and the first heap store faults into
     * the offender-reclaim path. The bounds differ by exactly that shift. */
    first = (unsigned long)((cur_brk - (unsigned long)V2_U_END + 4095UL) >> 12);
    last = (unsigned long)((target - (unsigned long)V2_U_END + 4095UL) >> 12);
    if (last > (unsigned long)V2_VPN_SLOTS)
        return (int64_t)cur_brk; /* defensive: clamped by lin_abi_brk already */
    /* The break region must be virgin: a page already mapped (code, data,
     * stack, a server's frame) is never stolen for the heap. */
    for (p = first; p < last; p++) /* bound: V2_VPN_SLOTS */
    {
        if (v2_vm_find(&caps, (unsigned long)tid, p) >= 0)
        {
            static int reported_busy;
            if (!reported_busy)
            {
                reported_busy = 1;
                kputs("LINUX: brk refused, vpn ");
                kputdec(p);
                kputs(" already mapped (image or stack)\n");
            }
            return (int64_t)cur_brk;
        }
    }
    for (done = first; done < last; done++) /* bound: V2_VPN_SLOTS */
    {
        int slot = frame_alloc_slot(&caps, (unsigned long)tid);
        if (slot < 0)
            break; /* pool exhausted */
        if (v2_map(&caps, (unsigned long)tid, (unsigned long)slot, done) != V2_OK)
        {
            caps.caps[tid][slot].valid = 0;
            frame_release(caps.caps[tid][slot].obj);
            break;
        }
    }
    if (done != last)
    {
        for (p = first; p < done; p++) /* bound: V2_VPN_SLOTS */
            lin_unmap_page((unsigned long)tid, p);
        return (int64_t)cur_brk;
    }
    v2_pte_sync((unsigned long)tid);
    t->brk = target;
    return (int64_t)target;
}

/* Defined beside the startup stack (below): one fresh RW page mapped through
 * the caps model. mmap needs it here, so it is declared ahead of use. */
static int lin_map_fresh_page(int tid, unsigned long vpn);

/* Largest mapping one mmap may create: the window minus the image and the
 * reserved stack pages, i.e. everything a program could legitimately ask for.
 * A larger request is -ENOMEM (Linux's answer when the address space cannot
 * hold it), not a truncated mapping. */

/* First free run of `npages` contiguous window pages below the reserved stack
 * region. Contiguity is not decoration: a caller treats the returned range as
 * one object (musl's allocator carves its arena out of it), so pages of that
 * run may not be interleaved with anything else. Returns the first vpn of the
 * run, or -1. */
static long lin_find_vpn_run(int tid, unsigned long npages)
{
    unsigned long vpn, run = 0;
    unsigned long limit = (unsigned long)V2_VPN_SLOTS - LIN_STACK_PAGES;
    if (npages == 0 || npages > limit)
        return -1;
    for (vpn = 0; vpn < limit; vpn++) /* bound: V2_VPN_SLOTS */
    {
        if (v2_vm_find(&caps, (unsigned long)tid, vpn) < 0)
        {
            run++;
            if (run == npages)
                return (long)(vpn + 1UL - npages);
        }
        else
            run = 0;
    }
    return -1;
}

/* mmap(NULL, len, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0).
 *
 * The frames come from the same pool, and the mapping goes into the same
 * window, as brk's growth: mmap is not a second memory model here, it is the
 * same one with an address chosen by the kernel. That matters because the
 * window is a hard budget - a program cannot get more memory than 64 pages
 * minus its image and stack, whatever it calls - and because reuse must find
 * these frames when the thread slot is recycled. */
static int64_t lin_mmap(int tid, uint64_t addr, uint64_t len, uint64_t prot, uint64_t flags, uint64_t fd,
                        uint64_t off)
{
    unsigned long npages, vpn0, vpn;
    long run;

    /* One-shot refusal diagnostics, like brk's: a libc that gets MAP_FAILED
     * reports only "out of memory", and the reason (wrong shape, no run of
     * that size, pool empty) is what a porting effort needs to know. */
#define LIN_MMAP_DIAG(msg)                                                                       \
    do                                                                                           \
    {                                                                                            \
        static int shown;                                                                        \
        if (!shown)                                                                              \
        {                                                                                        \
            shown = 1;                                                                           \
            kputs("LINUX: mmap refused (" msg ") len=");                                         \
            kputhex(len);                                                                        \
            kputs("\n");                                                                         \
        }                                                                                        \
    } while (0)

    if (!lin_abi_mmap_ok(flags, prot, fd, off))
    {
        LIN_MMAP_DIAG("not anonymous private RW");
        return lin_abi_err(LIN_ENOSYS);
    }
    if (len == 0)
        return lin_abi_err(LIN_EINVAL);
    npages = (unsigned long)((len + 4095ULL) >> 12);
    if (npages == 0 || npages > (unsigned long)V2_VPN_SLOTS - LIN_STACK_PAGES)
    {
        LIN_MMAP_DIAG("larger than the window");
        return lin_abi_err(LIN_ENOMEM);
    }
    /* The hint is advisory on Linux; honouring it would need MAP_FIXED
     * semantics, so it is ignored (legal: Linux may pick any address). */
    (void)addr;
    run = lin_find_vpn_run(tid, npages);
    if (run < 0)
    {
        LIN_MMAP_DIAG("no free run of pages");
        return lin_abi_err(LIN_ENOMEM);
    }
    vpn0 = (unsigned long)run;
    for (vpn = vpn0; vpn < vpn0 + npages; vpn++) /* bound: npages <= V2_VPN_SLOTS */
    {
        if (!lin_map_fresh_page(tid, vpn))
        {
            for (unsigned long u = vpn0; u < vpn; u++) /* bound: npages */
                lin_unmap_page((unsigned long)tid, u);
            LIN_MMAP_DIAG("frame pool empty");
            return lin_abi_err(LIN_ENOMEM);
        }
    }
    v2_pte_sync((unsigned long)tid);
#undef LIN_MMAP_DIAG
    return (int64_t)((uint64_t)V2_U_END + (uint64_t)vpn0 * 4096ULL);
}

/* munmap(addr, len): drop mappings created by lin_mmap (or a page of brk, which
 * Linux also allows). Linux's rules are kept exactly: a start that is not page
 * aligned is -EINVAL, and a range that is not fully mapped is -EINVAL rather
 * than a partial unmap (the kernel here refuses instead of pretending). */
static int64_t lin_munmap(int tid, uint64_t addr, uint64_t len)
{
    unsigned long vpn, npages;

    if ((addr & 4095ULL) != 0)
        return lin_abi_err(LIN_EINVAL);
    if (len == 0)
        return lin_abi_err(LIN_EINVAL);
    if (addr < (uint64_t)V2_U_END)
        return lin_abi_err(LIN_EINVAL);
    npages = (unsigned long)((len + 4095ULL) >> 12);
    vpn = (unsigned long)((addr - (uint64_t)V2_U_END) >> 12);
    if (vpn >= (unsigned long)V2_VPN_SLOTS || npages > (unsigned long)V2_VPN_SLOTS - vpn)
        return lin_abi_err(LIN_EINVAL);
    for (unsigned long i = 0; i < npages; i++) /* bound: npages */
    {
        if (v2_vm_find(&caps, (unsigned long)tid, vpn + i) < 0)
            return lin_abi_err(LIN_EINVAL);
    }
    for (unsigned long i = 0; i < npages; i++) /* bound: npages */
        lin_unmap_page((unsigned long)tid, vpn + i);
    v2_pte_sync((unsigned long)tid);
    return 0;
}

/* prlimit64(pid, res, new, old). Only the caller's own limits, and only to
 * read them: `new != NULL` is -EPERM. That is not a stub - there is no
 * privileged process here that could raise a limit, so an accepted set would
 * be a promise this kernel cannot keep (a shell could then "raise" NOFILE and
 * still get -EBADF from every open). */
static int64_t lin_prlimit(int tid, uint64_t pid, uint64_t res, uint64_t unew, uint64_t uold)
{
    uint64_t rl[2];
    if (pid != 0 && pid != (uint64_t)tid + 1)
        return lin_abi_err(LIN_EINVAL); /* pids are tid+1 (see GETPID) */
    if (!lin_abi_rlimit(res, &rl[0], &rl[1]))
        return lin_abi_err(LIN_EINVAL);
    if (unew != 0)
        return lin_abi_err(LIN_EPERM);
    if (uold != 0)
    {
        if (!lin_range_ok(tid, (uintptr_t)uold, sizeof(rl), V2_RIGHT_W))
            return lin_abi_err(LIN_EINVAL);
        u_copy_out((uintptr_t)uold, rl, sizeof(rl) / sizeof(rl[0]));
    }
    return 0;
}

/* Build the child's Linux startup stack and repoint its sp at it.
 *
 * This is the difference between "the syscall trap answers Linux numbers"
 * and "a libc can run": musl's _start reads argc/argv from sp and then scans
 * auxv for AT_PHDR/AT_PHNUM/AT_PHENT to find PT_TLS. A native compartment
 * needs none of it (its entry is our own asm, which sets up its own sp), so
 * only LINUX_SPAWN pays for it.
 *
 * The buffer is static for the same reason the ELF loader's page scratch is:
 * single hart, SIE masked in the trap path, halt never returns into the
 * epilogue, so a nested call cannot re-enter it. It is NOT on the trap stack
 * because ~350 bytes there is a stack-overflow vector on a 4 KiB SVM stack. */
/* Map one fresh RW page into `tid`'s window at window index `vpn`, through the
 * same model path the loader and brk use (frame_alloc_slot -> v2_map), so
 * reuse and teardown reclaim the frames without this file keeping a private
 * list that could drift from the caps table. Shared by the Linux startup
 * stack and mmap: both are "kernel-chosen pages inside the child's window".
 * Returns 1 on success, 0 when the page is taken or the pool is empty. */
static int lin_map_fresh_page(int tid, unsigned long vpn)
{
    int slot;
    if (v2_vm_find(&caps, (unsigned long)tid, vpn) >= 0)
        return 0; /* the image grew into the stack budget: fail closed */
    slot = frame_alloc_slot(&caps, (unsigned long)tid);
    if (slot < 0)
        return 0;
    if (v2_map(&caps, (unsigned long)tid, (unsigned long)slot, vpn) != V2_OK)
    {
        unsigned long frame = caps.caps[tid][slot].obj;
        caps.caps[tid][slot].valid = 0;
        frame_release(frame);
        return 0;
    }
    return 1;
}

int linux_abi_prepare_startup(int tid, const uint8_t *elf, uint32_t elf_size, const char *prog,
                              uint64_t image_base)
{
    static uint8_t stack[LIN_STARTUP_BUF];
    lin_startup_t in;
    uint64_t sp_top, sp, argc_rb;
    unsigned long used, vpn, vpn0;

    if (tid < 0 || tid >= NTHREADS || elf == 0 || elf_size == 0)
        return 0;
    /* A fresh program gets fresh descriptors: stdio open, nothing else. A
     * reused slot must not inherit the previous life's open devices. */
    for (int i = 0; i < LIN_FD_MAX; i++) /* bound: LIN_FD_MAX */
        lin_fd[tid][i] = (i < LIN_STDIO_MAX) ? LIN_FD_STDIO : LIN_FD_FREE;
    in.phdr = 0;
    in.phent = 0;
    in.phnum = 0;
    in.entry = threads[tid].sepc;
    /* phdr == 0 means "no PT_LOAD covers the table": the builder then omits
     * AT_PHDR instead of naming an address the program cannot read. */
    (void)v2_elf_phdr_va(elf, (size_t)elf_size, image_base, &in.phdr, &in.phent, &in.phnum);

    /* The stack lives in the child's own window, at the top, for the reason
     * LIN_STACK_PAGES documents: a libc's startup needs several pages, and a
     * single wired page faults before main(). Mapped through the model, so
     * the frames are part of the thread's footprint from its first
     * instruction and are reclaimed with the rest on reuse. */
    vpn0 = (unsigned long)V2_VPN_SLOTS - LIN_STACK_PAGES;
    for (vpn = vpn0; vpn < (unsigned long)V2_VPN_SLOTS; vpn++) /* bound: LIN_STACK_PAGES */
    {
        if (!lin_map_fresh_page(tid, vpn))
        {
            for (unsigned long u = vpn0; u < vpn; u++) /* bound: LIN_STACK_PAGES */
                lin_unmap_page((unsigned long)tid, u);
            return 0;
        }
    }
    v2_pte_sync((unsigned long)tid);
    sp_top = (uint64_t)V2_U_END + (uint64_t)V2_VPN_SLOTS * 4096ULL;
    sp = lin_build_startup_stack(stack, sizeof(stack), sp_top, prog ? prog : "linux", &in);
    if (sp == 0)
        return 0;
    used = lin_startup_used(sp_top, sp);
    /* The builder lays the frame out from the END of its buffer (buffer byte
     * `o` is at sp_top - (size - o)), so the bytes it used are the buffer's
     * TAIL, not its head: copying from `stack` sends sp_top-used bytes of
     * zeros, and the child starts with argc=0 and an auxv of zeros. That
     * failure is silent - musl computes a load base of 0 and jumps to a file
     * offset - so it is far cheaper to read argc back than to debug it. */
    u_copy_bytes_to((unsigned long)tid, (uintptr_t)sp, stack + sizeof(stack) - used, used);
    argc_rb = 0;
    u_read_bytes_to((unsigned long)tid, &argc_rb, (uintptr_t)sp, sizeof(argc_rb));
    if (argc_rb != 1)
    {
        kputs("LINUX: startup stack copy did not land (argc=");
        kputdec((unsigned long)argc_rb);
        kputs("), refusing to start the program\n");
        return 0;
    }
    threads[tid].regs[2] = sp;
    /* One line, because the two facts that make a libc work here (an auxv
     * was built, and it points at the phdrs in the child's own address
     * space) are invisible from the program's side when they go wrong. */
    kputs("LINUX: startup sp=");
    kputhex(sp);
    kputs(" phdr=");
    kputhex(in.phdr);
    kputs("\n");
    return 1;
}

/* exit(code): the thread dies here, exactly like a native UPark(1) - the
 * slot becomes T_DEAD and reusable, and its frames are reclaimed by whoever
 * reuses the slot (same contract as V2_INV_SPAWN's reuse block). */
__attribute__((noreturn)) static void lin_exit(int tid, uint64_t code)
{
    kputs("LINUX: exit ");
    kputdec((unsigned long)code);
    kputs(" (tid ");
    sbi_putchar((char)('0' + (tid % 10)));
    kputs(")\n");
    threads[tid].state = T_DEAD;
    threads[tid].wait_kind = V2_WK_NONE;
    threads[tid].ipc_ptr = 0;
    threads[tid].ipc_cap = 0;
    threads[tid].notify = 0;
    threads[tid].personality = 0;
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

/* Translate one trapped syscall. Returns 1 when it was consumed (it always
 * is: an unknown number is -ENOSYS, which a Linux program understands). */
int linux_abi_dispatch(int tid)
{
    uctx_t *t = &threads[tid];
    uint64_t nr = t->regs[17]; /* a7 */
    int64_t rc;

    switch (lin_abi_action(nr))
    {
    case LIN_ACT_WRITE:
        rc = lin_write(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_WRITEV:
        rc = lin_writev(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_READ:
        rc = lin_read(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_CLOSE:
        rc = lin_close(tid, t->regs[10]);
        break;
    case LIN_ACT_OPENAT:
        rc = lin_openat(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_GETCWD:
        rc = lin_getcwd(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_EXIT:
        lin_exit(tid, t->regs[10]); /* does not return */
    case LIN_ACT_BRK:
        rc = lin_brk(tid, t->regs[10]);
        break;
    case LIN_ACT_MMAP:
        rc = lin_mmap(tid, t->regs[10], t->regs[11], t->regs[12], t->regs[13], t->regs[14], t->regs[15]);
        break;
    case LIN_ACT_MUNMAP:
        rc = lin_munmap(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_GETPID:
    case LIN_ACT_GETTID:
    case LIN_ACT_SET_TID:
        /* Linux never returns 0 or a negative pid; +1 keeps tid 0 valid.
         * set_tid_address returns the caller's tid too, and the pointer it
         * was given is a futex/waitv hook: there are no non-main threads a
         * parent could join on, so it is recorded nowhere (documented). */
        rc = (int64_t)tid + 1;
        break;
    case LIN_ACT_GETUID:
        rc = 0; /* one uid exists; there is no user database to consult */
        break;
    case LIN_ACT_ROBUST:
        /* A robust futex list exists so a dying thread releases locks. There
         * are no futexes to release, so there is nothing to record or walk. */
        rc = 0;
        break;
    case LIN_ACT_SIGPROCMASK:
        /* A mask is only observable through delivery, and nothing is ever
         * delivered: accepting it does not change any behaviour a program
         * can see, unlike accepting a handler (which it would rely on). */
        rc = 0;
        break;
    case LIN_ACT_SIGACTION:
        rc = lin_sigaction(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_UNAME:
        rc = lin_uname(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_MPROTECT:
        rc = lin_mprotect(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_CLOCK_GETTIME:
        rc = lin_clock(tid, t->regs[10], t->regs[11], 0, rdtime());
        break;
    case LIN_ACT_CLOCK_GETRES:
        rc = lin_clock(tid, t->regs[10], t->regs[11], 1, rdtime());
        break;
    case LIN_ACT_PRLIMIT:
        rc = lin_prlimit(tid, t->regs[10], t->regs[11], t->regs[12], t->regs[13]);
        break;
    case LIN_ACT_YIELD:
        /* A real reschedule through the native path. sys_yield() advances
         * sepc itself (it is what V2_YIELD calls), so doing it here too would
         * skip the instruction after the ecall - the demo faulted on exactly
         * that when this was first written. The result goes in a0 before the
         * switch, so the thread sees 0 when it is scheduled again. */
        t->regs[10] = 0;
        sys_yield();
        return 1;
    default:
        /* The one place a gap becomes visible instead of silent. -ENOSYS is
         * what the program needs; the line is what the person porting it
         * needs, and it prints once per number. */
        lin_note_unknown(tid, nr);
        rc = lin_abi_err(LIN_ENOSYS);
        break;
    }
    t->sepc += 4;
    t->regs[10] = (uint64_t)rc;
    return 1;
}
