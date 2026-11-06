OUTPUT_ARCH(riscv)
ENTRY(_start)
KBASE = 0x80200000;
UBASE_TEXT = 0x80400000;
UBASE_DATA = 0x80600000;
UBASE_STACK = 0x81000000;
SECTIONS {
    . = KBASE;
    _stext = .;
    .text : { *(.text.start) *(.text*) }
    .rodata : { *(.rodata*) }
    _erx = .;
    .data : { *(.data*) }
    _bss = .;
    .bss : { *(.bss*) *(COMMON) }
    /* K9: one reserved page below the S-mode trap stack. pagetable_init
     * clears its kernel-image leaf, so a downward overflow faults instead
     * of silently corrupting adjacent .bss. The page stays inside the
     * 2 MB kernel window (KBASE..UBASE_TEXT). */
    . = ALIGN(4096);
    _trap_guard = .;
    . += 4096;
    .trap_stack (NOLOAD) : { *(.trap_stack) }
    . = ALIGN(4096);
    _bss_end = .;
    _kbase = KBASE;
    PROVIDE(__global_pointer$ = KBASE + 0x800);
    /* U-mode image: separate sections so page tables can split perms. */
    . = UBASE_TEXT;
    .utext : { *(.utext*) }
    . = UBASE_DATA;
    .udata : { *(.udata*) }
    /* R1.1 private per-thread stacks: one page-aligned window per thread
     * inside the single 2 MB region at UBASE_STACK (VPN[1] 8 of the user
     * half). ustack_a is anchored first so tid 0's window base is exactly
     * UBASE_STACK; the kernel asserts that at boot ("XREAD: tid=0 stack base
     * ok") and the QEMU cross-thread probe (kernel/user.c test_cap_thread,
     * tid 7) reads UBASE_STACK. */
    . = UBASE_STACK;
    .ustack : { *(.ustack_anchor) *(.ustack) }
    _user_end = .;
}
