/*
 * tty_debug.h - UART debug helpers and log policy.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_DEBUG_H
#define TTY_DEBUG_H

/* -----------------------------------------------------------------------
 * Debug helpers (UART ecall)
 * ----------------------------------------------------------------------- */
static inline void dbg_putc(char c)
{
#ifdef __riscv
    asm volatile("li a7, 1; mv a0, %0; ecall" ::"r"((long)(unsigned char)c) : "a0", "a7");
#else
    (void)c; /* host unit tests link this TU; no RISC-V UART there */
#endif
}
static inline void dbg_puts(const char *s)
{
    while (*s)
        dbg_putc(*s++);
}

/* Log policy: the TTY's per-read notes are per-event trace (one per
 * keystroke batch), so they are DBG and stay off the boot terminal. The
 * wake line stays: a smoke gate greps it as proof a typed line reached the
 * shell, and it fires once per completed line, not per character. */
#define U_LOG_PUTS(s) dbg_puts(s)
#include "services/u_log.h"

#endif /* TTY_DEBUG_H */
