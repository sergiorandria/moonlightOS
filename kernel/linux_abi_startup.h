/*
 * linux_abi_startup.h - page mapper and Linux startup stack builder.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_STARTUP_H
#define LINUX_ABI_STARTUP_H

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
    threads[tid].sig_pending = 0;
    threads[tid].sig_ignored = 0;
    threads[tid].sig_stopped = 0;
    threads[tid].grnd_pending = 0;
    threads[tid].grnd_inflight = 0;
    threads[tid].personality = 0;
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

#endif /* LINUX_ABI_STARTUP_H */
