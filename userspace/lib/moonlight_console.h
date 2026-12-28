/*
 * moonlight_console.h - RISC-V console and information invoke stubs.
 *
 * Verbatim split from moonlight.c; included only by moonlight.c
 * in the relevant RISC-V or host-sim branch. Not standalone:
 * shares syscall helpers defined in earlier unity headers.
 */
#ifndef LIB_MOONLIGHT_CONSOLE_H
#define LIB_MOONLIGHT_CONSOLE_H

int moonlight_putc(char c)
{
    return (int)raw_ecall(MOONLIGHT_SYS_PUTC, (long)(unsigned char)c, 0, 0);
}

int moonlight_getc(void)
{
    /* No V2 console-input ecall exists (input arrives via virtio-input IRQ
     * -> NOTIFY, consumed by the input server, not by raw ecalls). Never
     * trap: report RX-empty (-1, never blocks) per the header contract. */
    return -1;
}

int moonlight_sysinfo(void *out, unsigned long len)
{
    /* V2_INVOKE(SYSINFO, buf, len). a3 is reserved (the kernel ignores it),
     * so raw_ecall's three-argument form is sufficient. */
    return (int)raw_ecall(MOONLIGHT_SYS_INVOKE, MOONLIGHT_INV_SYSINFO,
                          (long)out, (long)len);
}

int moonlight_klog(char *out, unsigned long cap)
{
    /* V2_INVOKE(KLOG, buf, cap): bytes copied, or negative kernel error. */
    return (int)raw_ecall(MOONLIGHT_SYS_INVOKE, MOONLIGHT_INV_KLOG,
                          (long)out, (long)cap);
}

#endif /* LIB_MOONLIGHT_CONSOLE_H */
