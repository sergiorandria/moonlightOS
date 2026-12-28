/*
 * moonlight_host_console.h - weak host-sim console rerouting to stdio.
 *
 * Verbatim split from moonlight.c; included only by moonlight.c
 * in the relevant RISC-V or host-sim branch. Not standalone:
 * shares syscall helpers defined in earlier unity headers.
 */
#ifndef LIB_MOONLIGHT_HOST_CONSOLE_H
#define LIB_MOONLIGHT_HOST_CONSOLE_H

/* Host-sim console reroutes to stdio so shell logic runs in unit tests.
 * Weak so tests can override with scripted input/output buffers. */
__attribute__((weak)) int moonlight_putc(char c)
{
    return putchar(c);
}
__attribute__((weak)) int moonlight_getc(void)
{
    return -1;
}

#endif /* LIB_MOONLIGHT_HOST_CONSOLE_H */
