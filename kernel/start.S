    /* v2 S-mode entry. OpenSBI: a0=hartid, a1=dtb, mode=S. */
    .section .text.start, "ax", @progbits
    .align 2
    .global _start
    .type _start, @function


/* Capability-mode address/load/store helpers. In purecap mode pointers
 * are capabilities: `la` does not exist, and pointer values must move
 * with lc/sc or provenance is truncated away. auipcc/caddi %pcrel derives
 * a PCC-bounded capability for the symbol (kernel image is far inside
 * the +/-2GiB pcrel range). Integer loads/stores and sscratch keep the
 * DDC/address convention the purecap C code already uses
 * (kboot_threads.h: __builtin_cheri_address_get). Stock: la/ld/sd. */
#ifdef __CHERI_PURE_CAPABILITY__
.macro LA_CAP rd, sym
1:  auipcc c\rd, %pcrel_hi(\sym)
    caddi c\rd, c\rd, %pcrel_lo(1b)
.endm
.macro LD_CAP rd, off, rs
    lc c\rd, \off(c\rs)
.endm
.macro ST_CAP src, off, rs
    sc c\src, \off(c\rs)
.endm
#else
.macro LA_CAP rd, sym
    la \rd, \sym
.endm
.macro LD_CAP rd, off, rs
    ld \rd, \off(\rs)
.endm
.macro ST_CAP src, off, rs
    sd \src, \off(\rs)
.endm
#endif
_start:
    mv t0, a0
    bnez t0, .Lpark            /* hart0 only */
    .option push
    .option norelax
    LA_CAP gp, __global_pointer$
    .option pop
    LA_CAP t0, kstack_top
    LD_CAP sp, 0, t0
    LA_CAP t0, _bss
    LA_CAP t1, _bss_end
    beq t0, t1, .Lbss_done
.Lbss_clear:
    sd zero, 0(t0)
    addi t0, t0, 8
    bltu t0, t1, .Lbss_clear
.Lbss_done:
    LA_CAP tp, hart_states         /* tp = &hart_states[0] (SMP step 2a) */
    LA_CAP t0, s_trap_entry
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
    LA_CAP gp, __global_pointer$
    .option pop
    LA_CAP t0, kstacks
    slli t1, s0, 13          /* hart * 8192 */
    add sp, t0, t1
    li t2, 8192
    add sp, sp, t2
    LA_CAP t0, trap_stacks
    slli t1, s0, 12          /* hart * 4096 */
    add t0, t0, t1
    li t2, 4072              /* usable top = physical top - 24 (preset above) */
    add t0, t0, t2
    csrw sscratch, t0
    LA_CAP t1, hart_states
    slli t2, s0, 5           /* hart * 32 (sizeof hart_state_t) */
    add t1, t1, t2
    ST_CAP t1, 16, t0            /* preset slot: hart_state* above usable top */
    LA_CAP t0, s_trap_entry
    csrw stvec, t0
    li t1, (1 << 1) | (1 << 5) | (1 << 9)
    csrw sie, t1             /* SSIE+STIE+SEIE: shootdown IPI + timer + PLIC */
    mv a0, s0
    call smp_secondary_entry
    j .Lpark                 /* unreachable: entry is noreturn */
