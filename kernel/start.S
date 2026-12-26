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
    la t0, s_trap_entry
    csrw stvec, t0
    csrw sie, zero           /* stay dark until step 2 schedules here */
    mv a0, s0
    call smp_secondary_entry
    j .Lpark                 /* unreachable: entry is noreturn */
