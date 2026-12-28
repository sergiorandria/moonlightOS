/*
 * lin_abi_brk.h - translator hooks and brk semantics.
 *
 * Verbatim split from linux_abi.h; included only by linux_abi.h in
 * each including single-TU build. Not standalone: depends on the
 * Linux ABI constants and types defined by earlier unity headers.
 */
#ifndef V2_LIN_ABI_BRK_H
#define V2_LIN_ABI_BRK_H

/* brk semantics, exactly as Linux defines them for a program that has no
 * growable heap yet:
 *   req == 0            -> report the current break
 *   req <= current      -> shrink (always allowed, no memory to free)
 *   req <= limit        -> grow
 *   req >  limit        -> FAIL, which Linux reports by returning the OLD
 *                          break (the caller must compare, not read errno)
 * `limit` is the highest break the loader mapped; stage 1 passes `current`,
 * so every grow attempt is refused honestly instead of handing back an
 * address that would fault on first store. */
/* ---- The translator (kernel/linux_abi.c) -------------------------------
 * Declared here so the trap hook needs one include. The personality itself is
 * threads[].personality (kernel/kinternal.h), which the spawn path sets; the
 * host test only exercises the pure helpers above and never links these. */
int linux_abi_active(int tid);   /* is this thread a Linux program? */
int linux_abi_dispatch(int tid); /* translate one trapped syscall; 1 = consumed */
/* Build the child's initial stack (argc/argv/envp/auxv) from an initrd ELF
 * and point its sp at it. Returns 1 on success, 0 when the stack cannot be
 * laid out (the child then starts with a bare sp, which is what every
 * native compartment gets). Called by LINUX_SPAWN only: a native thread has
 * no reason to pay for an auxv it will never read.
 *
 * `image_base` is the base the image was ACTUALLY loaded at, because AT_PHDR
 * must name the phdrs in the child's own address space: 0 for an ET_EXEC
 * (loaded in place, as its link-time addresses demand) and LINUX_IMAGE_BASE
 * for an ET_DYN static PIE (slid above the native frame window). Passing the
 * PIE base for an ET_EXEC names an phdr address the program cannot read. */
int linux_abi_prepare_startup(int tid, const uint8_t *elf, uint32_t elf_size, const char *prog,
                              uint64_t image_base);

static inline unsigned long lin_abi_brk(unsigned long current, unsigned long req, unsigned long limit)
{
    if (req == 0)
        return current;
    if (req <= current)
        return req;
    if (req > limit)
        return current;
    return req;
}

#endif /* V2_LIN_ABI_BRK_H */
