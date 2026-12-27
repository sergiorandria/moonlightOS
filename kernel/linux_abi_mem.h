/*
 * linux_abi_mem.h - brk, mmap, munmap and rlimit over the frame window.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_MEM_H
#define LINUX_ABI_MEM_H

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

#endif /* LINUX_ABI_MEM_H */
