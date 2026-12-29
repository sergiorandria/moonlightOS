    /* v2 S-mode trap entry. ctx layout (mirrors uctx_t in kboot.c):
     * regs[0..31] at i*8 (x0 slot unused), sepc at 256. Frame = thread ctx
     * itself (cur_ctx): save in place, C handler edits, restore or switch.
     * sscratch holds the trap-stack top on entry, user sp inside. */
    .section .text, "ax", @progbits
    .align 2
    .global s_trap_entry
    .type s_trap_entry, @function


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
s_trap_entry:
    csrrw sp, sscratch, sp
    addi sp, sp, -32
    sd t0, 0(sp)                    /* stash user t0 */
    sd t1, 8(sp)                    /* stash t1-t3: acquire clobbers all three */
    sd t2, 16(sp)
    sd t3, 24(sp)
    /* SSIP fast path (SMP 3c shootdown): sfence + resume, no BKL, no
     * ctx save. Safe mid-critical-section: touches only this hart's
     * tlb_seen. Every other cause takes the full path below. */
    csrr t1, scause
    srli t2, t1, 63
    beqz t2, 671f
    andi t2, t1, 0x3ff
    li t3, 1
    bne t2, t3, 671f
    li t1, 2
    csrc sip, t1           /* clear SSIP */
    LD_CAP t0, 48, sp          /* hart_state* preset */
    LA_CAP t1, v2_tlb_gen
    ld t1, 0(t1)
    ld t2, 24(t0)          /* tlb_seen */
    beq t1, t2, 670f
    sfence.vma
    sd t1, 24(t0)
670: ld t0, 0(sp)           /* restore stashed t0-t3 */
    ld t1, 8(sp)
    ld t2, 16(sp)
    ld t3, 24(sp)
    addi sp, sp, 32
    csrrw sp, sscratch, sp
    sret
671: /* BKL acquire BEFORE touching ctx: entry saves race other-hart
     * handler writes to threads[] without it (torn ctx at -smp 2). */
    LA_CAP t1, v2_bkl
    li t2, 1
672: amoswap.w.aqrl t3, t2, (t1)
    beqz t3, 673f
    wfi
    j 672b
673: fence iorw, iorw
    ld t1, 8(sp)                    /* restore user t1/t2/t3 */
    ld t2, 16(sp)
    ld t3, 24(sp)
    LD_CAP t0, 48, sp                   /* hart_state* preset at usable_top+16 */
    LD_CAP t0, 8, t0                    /* t0 = cur_ctx (hart_state+8) */
    sd ra, 8(t0)
    sd gp, 24(t0)
    /* x2 (sp) saved from sscratch below */
    sd tp, 32(t0)
    sd t1, 48(t0)
    sd t2, 56(t0)
    sd s0, 64(t0)
    sd s1, 72(t0)
    sd a0, 80(t0)
    sd a1, 88(t0)
    sd a2, 96(t0)
    sd a3, 104(t0)
    sd a4, 112(t0)
    sd a5, 120(t0)
    sd a6, 128(t0)
    sd a7, 136(t0)
    sd s2, 144(t0)
    sd s3, 152(t0)
    sd s4, 160(t0)
    sd s5, 168(t0)
    sd s6, 176(t0)
    sd s7, 184(t0)
    sd s8, 192(t0)
    sd s9, 200(t0)
    sd s10, 208(t0)
    sd s11, 216(t0)
    sd t3, 224(t0)
    sd t4, 232(t0)
    sd t5, 240(t0)
    sd t6, 248(t0)
    csrr t1, sscratch
    sd t1, 16(t0)                   /* user sp -> x2 slot */
    ld t1, 0(sp)
    sd t1, 40(t0)                   /* user t0 -> x5 slot */
    csrr t1, sepc
    sd t1, 256(t0)
    addi sp, sp, 32
    LD_CAP tp, 16, sp                   /* kernel tp = hart_state (preset slot) */
    LA_CAP t1, v2_tlb_gen                /* lazy shootdown: flush if gen moved */
    ld t1, 0(t1)
    ld t2, 24(tp)
    beq t1, t2, 669f
    sfence.vma
    sd t1, 24(tp)
669:
    csrr a0, scause
    mv a1, t0
    call s_trap_handler             /* (cause, ctx); returns or switches */
    /* Non-switch return: release BKL, then restore from cur_ctx. */
    LA_CAP t1, v2_bkl
    fence iorw, iorw
    sw zero, 0(t1)
    fence iorw, ow
    ld t0, 16(sp)
    LD_CAP t0, 8, t0
    ld t1, 256(t0)
    csrw sepc, t1
    ld t1, 16(t0)
    csrw sscratch, t1               /* user sp back to sscratch */
    ld ra, 8(t0)
    ld gp, 24(t0)
    ld tp, 32(t0)
    ld t1, 48(t0)
    ld t2, 56(t0)
    ld s0, 64(t0)
    ld s1, 72(t0)
    ld a0, 80(t0)
    ld a1, 88(t0)
    ld a2, 96(t0)
    ld a3, 104(t0)
    ld a4, 112(t0)
    ld a5, 120(t0)
    ld a6, 128(t0)
    ld a7, 136(t0)
    ld s2, 144(t0)
    ld s3, 152(t0)
    ld s4, 160(t0)
    ld s5, 168(t0)
    ld s6, 176(t0)
    ld s7, 184(t0)
    ld s8, 192(t0)
    ld s9, 200(t0)
    ld s10, 208(t0)
    ld s11, 216(t0)
    ld t3, 224(t0)
    ld t4, 232(t0)
    ld t5, 240(t0)
    ld t6, 248(t0)
    ld t0, 40(t0)
    csrrw sp, sscratch, sp
    sret

    /* u_enter(ctx, trap_top, hart_state): enter/switch to a U thread,
     * noreturn. Works from kboot (sp=kstack) and handler (sp=trap). */
    .global u_enter
    .type u_enter, @function
u_enter:
    ld t0, 256(a0)
    csrw sepc, t0
    li t0, (1 << 5)
    csrs sstatus, t0                /* SPIE=1 */
    li t0, (1 << 8)
    csrc sstatus, t0                /* SPP=0 (U-mode) */
    ST_CAP a2, 16, a1                   /* preset hart_state* above usable top */
    csrw sscratch, a1
    ld t1, 16(a0)
    mv sp, t1                       /* new user sp */
    ld ra, 8(a0)
    ld gp, 24(a0)
    ld tp, 32(a0)
    ld t1, 48(a0)
    ld t2, 56(a0)
    ld s0, 64(a0)
    ld s1, 72(a0)
    ld a1, 88(a0)
    ld a2, 96(a0)
    ld a3, 104(a0)
    ld a4, 112(a0)
    ld a5, 120(a0)
    ld a6, 128(a0)
    ld a7, 136(a0)
    ld s2, 144(a0)
    ld s3, 152(a0)
    ld s4, 160(a0)
    ld s5, 168(a0)
    ld s6, 176(a0)
    ld s7, 184(a0)
    ld s8, 192(a0)
    ld s9, 200(a0)
    ld s10, 208(a0)
    ld s11, 216(a0)
    ld t3, 224(a0)
    ld t4, 232(a0)
    ld t5, 240(a0)
    ld t6, 248(a0)
    ld t0, 40(a0)
    ld a0, 80(a0)
    sret
