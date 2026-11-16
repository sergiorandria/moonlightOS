    /* apps/start.S - entry point for a standalone app ELF.
     *
     * The kernel SPAWNs an initrd image by setting sepc=e_entry with sp
     * already installed, so _v2_start (the linker script's ENTRY) only has to
     * establish gp and call the app's main. The server sent the close event
     * before destroying the window, so returning from app_main means the app
     * is finished: PARK a0=1 is u_exit, which returns this compartment to
     * T_DEAD for the next SPAWN (a parked app would leak the slot). */
    .section .text._v2_start, "ax", @progbits
    .align 2
    .global _v2_start
    .type _v2_start, @function
_v2_start:
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    call app_main
.Lapp_exit:
    li a0, 1          /* a0=1: terminate this thread (T_DEAD) */
    li a7, 2          /* V2_PARK */
    ecall
    j .Lapp_exit
