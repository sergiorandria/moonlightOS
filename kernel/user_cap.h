/*
 * user_cap.h - mem_server fallback and capability/stack-probe thread.
 *
 * Verbatim split from user.c; included only by user.c as the single
 * kernel translation unit. Not standalone: shares file-scope
 * helpers and stack symbols defined earlier in the TU.
 */
#ifndef USER_CAP_H
#define USER_CAP_H

/* mem_server_main: in-kernel fallback used only if the initrd ELF fails to
 * spawn (kboot sets this sepc first, elf_loader_spawn overwrites it). It is
 * a liveness service: MSG_PING -> MSG_PONG, everything else refused. It
 * cannot serve another thread's memory because V2_INVOKE acts on `cur`
 * (this thread); see userspace/mem_server/v2_main.c and finding S6. */
__attribute__((section(".utext"), noinline)) void mem_server_main(void)
{
    uint64_t buf[4];
    unsigned long snd;
    unsigned long qb;
    unsigned long ovf;
    long n;

    uputc('M');
    uputc('E');
    uputc('M');
    uputc('\n');

    for (;;)
    { /* bound: ∞ — service loop */
        n = urecv(2, buf, 4, &snd, &qb, &ovf);
        if (n < 1)
            continue;
        uint64_t resp[1] = {((long)buf[0] == (long)MSG_PING)
                                ? (uint64_t)MSG_PONG
                                : (uint64_t)RESP_ERR};
        usend(snd, resp, 1);
    }
}

/* test_cap_thread: exercises the capability system end-to-end
 * PT_ALLOC → MAP → WRITE (real frame) → DIRECT read of the mapped VA
 * (no syscall) → READ invoke → CAP OK. vpn 0 maps VA 0x80800000 (the
 * frame window base, kernel/ipc.h V2_U_FRAME_BASE). Pattern bytes are
 * built from a runtime variable: a 64-bit literal loaded by U-mode code
 * would pull a literal pool into kernel .rodata (U=0) and fault. */
__attribute__((section(".utext"), noinline)) void test_cap_thread(void)
{
    long i;
    int n_ok;
    uputc('C');
    uputc('A');
    uputc('P');
    uputc('\n');

    /* Step 1: PT_ALLOC — allocate a frame, get a cap in our table */
    long rc = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }

    /* Step 2: MAP — map the frame at VPN 0. (vpn 0x200 >= V2_VPN_SLOTS
     * is now correctly rejected by the kernel since Task 3.) */
    rc = u_invoke(V2_INV_MAP, 0, 0, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }

    /* Step 3: WRITE — the invoke copies this 8-byte pattern word (two
     * 0xcafebeef uint32 lanes) into the REAL frame backing vpn 0. The
     * pattern bytes are built from a runtime value x: the compiler would
     * otherwise constant-fold past the FAIL/PARK branches (rc is provably
     * 0 there) and pool the 8-byte pattern into kernel .text, where U-mode
     * cannot read it (load page fault). Feeding the stack address of pat
     * into x makes the value genuinely runtime and defeats the fold. */
    uint64_t pat = 0;
    uint32_t x = 0xcafebeefUL ^ (uint32_t)(uintptr_t)&pat;
    volatile uint8_t *pb = (volatile uint8_t *)&pat;
    for (i = 0; i < 8; i++) /* bound: 8 (pattern bytes) */
        pb[i] = (uint8_t)(x >> (((uint32_t)i & 3) * 8));
    rc = u_invoke(V2_INV_WRITE, 0, (long)&pat, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }

    /* Step 4: DIRECT read of the mapped VA 0x80800000 (vpn 0) — no
     * syscall. The CPU walks the real leaf PTE installed by MAP, so the
     * 2 matching uint32 lanes prove the mapping is real hardware. */
    volatile uint32_t *va = (volatile uint32_t *)0x80800000UL;
    n_ok = 0;
    for (i = 0; i < 2; i++) /* bound: 2 (pattern uint32 lanes) */
        if (va[i] == x)
            n_ok++;
    if (n_ok != 2)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    /* DU marker: every word matched through the real leaf PTE */
    uputc('D');
    uputc('U');
    uputc(':');
    uputc(' ');
    uputc('v');
    uputc('p');
    uputc('n');
    uputc('0');
    uputc(' ');
    uputc('m');
    uputc('i');
    uputc('r');
    uputc('r');
    uputc('o');
    uputc('r');
    uputc('e');
    uputc('d');
    uputc(' ');
    uputdec(n_ok);
    uputc('/');
    uputc('2');
    uputc('\n');

    /* Step 5: READ — the invoke copies the 8-byte word back from the real
     * frame into the user buffer; the pattern bytes must still match. */
    uint64_t rb = 0;
    rc = u_invoke(V2_INV_READ, 0, (long)&rb, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    {
        const volatile uint8_t *rbb = (const volatile uint8_t *)&rb;
        for (i = 0; i < 8; i++) /* bound: 8 (read-back bytes) */
            if (rbb[i] != (uint8_t)(x >> (((uint32_t)i & 3) * 8)))
            {
                uputc('F');
                uputc('A');
                uputc('I');
                uputc('L');
                upark();
            }
    }

    uputc('O');
    uputc('K');
    uputc('\n');

    /* ---- Negative tests: prove fail-closed behavior (Task 8) ----
     * Each test expects rc<0; a 'P' is printed on each success. After all
     * four pass, a lone `NP` line is emitted. The gate asserts that marker
     * whole-line, so start it on a fresh line (otherwise it is a suffix of
     * the "PPPP" run and only a substring match). */

    /* 1. MAP bad slot: slot V2_CAP_SLOTS (out of bounds) must be rejected. */
    rc = u_invoke(V2_INV_MAP, 0, 0, 0x200);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    /* 2. READ to a pointer inside the text region (0x80400000..0x80600000)
     *    must fail the data-range check (hardening proof). */
    volatile uint64_t *text_ptr = (volatile uint64_t *)0x80400000UL;
    rc = u_invoke(V2_INV_READ, 0, (long)text_ptr, 0);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    /* 3. UNMAP vpn 0, then READ must fail (mapping gone). */
    rc = u_invoke(V2_INV_UNMAP, 0, 0, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    rc = u_invoke(V2_INV_READ, 0, (long)&rb, 0);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    /* 4. READ to a pointer past the data region (0x80800000+) must fail. */
    volatile uint64_t *oob_ptr = (volatile uint64_t *)0x80800000UL;
    rc = u_invoke(V2_INV_READ, 0, (long)oob_ptr, 0);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    uputc('\n'); /* close the per-test P run: NP must be its own line */
    uputc('N');
    uputc('P');
    uputc('\n'); /* negative-passed */

    /* ---- R1.1 cross-thread stack probe (the gate's QEMU proof) ----
     * tid 7 reads UBASE_STACK, the VA the kernel pins to tid 0's private
     * stack base (linker.ld .ustack_anchor, checked at boot by "XREAD:
     * tid=0 stack base ok"). With a private l0_stack table per thread,
     * tid 7 has NO leaf for that VA, so this load traps ("[fault] tcb=7
     * ... addr=0x81000000") and the kernel retires tid 7 via the R1.5
     * reclaim (equivalent to the udie() this replaces). If the mapping
     * ever regresses (tid 0's stack reachable from tid 7), the load
     * returns and the marker below prints; the gate pins it ABSENT
     * (fail-closed inverse assertion).
     *
     * The probe lives HERE, not in moonsh (tid 1), so the inevitable trap
     * retires this throwaway scratch thread instead of parking the shell
     * before its prompt. The demo's own markers (CAP/OK/DU/NP) all printed
     * above, so retirement cannot erase them. */
    volatile uint8_t *other_stack = (volatile uint8_t *)0x81000000UL;
    uint8_t v = *other_stack; /* faults unless another thread's stack leaked in */
    (void)v;
    uputc('X');
    uputc('R');
    uputc('E');
    uputc('A');
    uputc('D');
    uputc(':');
    uputc(' ');
    uputc('t');
    uputc('i');
    uputc('d');
    uputc('=');
    uputc('7');
    uputc(' ');
    uputc('r');
    uputc('e');
    uputc('a');
    uputc('d');
    uputc(' ');
    uputc('t');
    uputc('i');
    uputc('d');
    uputc('=');
    uputc('0');
    uputc(' ');
    uputc('s');
    uputc('t');
    uputc('a');
    uputc('c');
    uputc('k');
    uputc('\n');
    /* Reached ONLY on regression: park loudly rather than fall off. */
    upark();
}

#endif /* USER_CAP_H */
