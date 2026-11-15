/* userspace/linuxdemo/start.S - entry for the Linux ABI demo.
 *
 * v2_user.ld places .text._v2_start first and the kernel spawns by loading
 * that segment, setting sepc to its base with sp already installed - there
 * is no a0 convention, so this sets gp and calls the C entry itself.
 *
 * When the program returns, it leaves through exit(2) with the C return
 * value as the status: a Linux program does not "return from main" into a
 * CRT, it exits, and going through the syscall keeps that boundary honest
 * (the kernel prints the exit marker, since the thread is gone after it).
 */
    .section .text._v2_start, "ax", @progbits
    .align 2
    .global _v2_start
    .type _v2_start, @function
_v2_start:
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    call linux_main
    li a7, 93            /* LIN_SYS_EXIT */
    ecall                /* does not return */
.Lhang:
    j .Lhang
