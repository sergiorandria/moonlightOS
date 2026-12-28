/*
 * shell_tty_io.h - TTY session constants, platform hook and engine includes.
 *
 * Verbatim split from shell_tty.c; included only by shell_tty.c in
 * the shell single-TU build. Not standalone: shares TTY constants,
 * shell engine state and helpers defined in earlier headers.
 */
#ifndef SHELL_TTY_IO_H
#define SHELL_TTY_IO_H

#define TTY_LINE_MAX 256
#define SHELL_TTY_ID 0 /* Use TTY 0 (console F1) */
#define SHELL_TID 1    /* Shell is thread 1 */

/* Engine I/O hooks (shell_core.h externs), TTY-backed. Only
 * shell_platform_write and moonlight_yield are used on target
 * (the engine's putc declaration is currently uncalled). */
__attribute__((noinline)) static void shell_platform_write(const char *s, int len)
{
    if (s && len > 0)
    {
        /* Pacing now lives inside tty_write (one yield per 16-byte chunk:
         * 1:1 producer discipline, see there). */
        tty_write(SHELL_TID, SHELL_TTY_ID, s, (uint32_t)len);
    }
}

#include "shell_core.h"
#include "services/sysinfo.h"

#endif /* SHELL_TTY_IO_H */
