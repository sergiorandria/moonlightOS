    /* v2 S-mode entry. OpenSBI: a0=hartid, a1=dtb, mode=S. */
    .section .text.start, "ax", @progbits
    .align 2
    .global _start
    .type _start, @function
_start:
    mv t0, a0
    bnez t0, .Lpark            /* hart0 only */
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    la t0, kstack_top
    ld sp, 0(t0)
    la t0, _bss
    la t1, _bss_end
    beq t0, t1, .Lbss_done
.Lbss_clear:
    sd zero, 0(t0)
    addi t0, t0, 8
    bltu t0, t1, .Lbss_clear
.Lbss_done:
    la tp, hart_states         /* tp = &hart_states[0] (SMP step 2a) */
    la t0, s_trap_entry
    csrw stvec, t0
    mv s0, a1                  /* dtb, reserved */
    call kboot
.Lpark:
    wfi
    j .Lpark

    /* SMP step 1 secondary entry (SBI HSM hart_start target).
     * a0 = hartid, a1 = opaque (unused). Hart >= V2_SMP_MAX_HARTS (8)
     * parks immediately. Runs on its own sched.c stack/trap stack,
     * interrupts dark, then smp_secondary_entry (BKL handshake). */
    .global _start_hart
    .type _start_hart, @function
_start_hart:
    csrw sie, zero           /* mask first: no trap to firmware vector */
    li t1, 8
    bgeu a0, t1, .Lpark
    mv s0, a0
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    la t0, kstacks
    slli t1, s0, 13          /* hart * 8192 */
    add sp, t0, t1
    li t2, 8192
    add sp, sp, t2
    la t0, trap_stacks
    slli t1, s0, 12          /* hart * 4096 */
    add t0, t0, t1
    li t2, 4072              /* usable top = physical top - 24 (preset above) */
    add t0, t0, t2
    csrw sscratch, t0
    la t1, hart_states
    slli t2, s0, 3
    slli t3, s0, 4
    add t2, t2, t3           /* hart * 24 (sizeof hart_state_t) */
    add t1, t1, t2
    sd t1, 16(t0)            /* preset slot: hart_state* above usable top */
    la t0, s_trap_entry
    csrw stvec, t0
    li t1, (1 << 5) | (1 << 9)
    csrw sie, t1             /* STIE+SEIE: timer + PLIC S-context (step 3a) */
    mv a0, s0
    call smp_secondary_entry
    j .Lpark                 /* unreachable: entry is noreturn */
