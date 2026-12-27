/*
 * shell_http_state.h - single-threaded client state and request buffer.
 *
 * Verbatim split from shell_http.h; included only by shell_http.h in
 * the shell single-TU build. Not standalone: shares client state and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_HTTP_STATE_H
#define SHELL_HTTP_STATE_H

/* Last transport/service failure (0 when the last call succeeded). */
static int sh_http_rc;
/* `wget -o <file>` skips the HTTP header block before storing body bytes. The
 * rolling window matches either terminator ("\r\n\r\n" or a bare "\n\n"), and
 * it carries across segments: a terminator may straddle two S_DATA replies. */
static int sh_http_skip_hdr;
static unsigned long sh_http_hdr_win;
/* Word 2 of the last reply. S_DATA carries the grant slot there (the kernel
 * picks it with GRANT_ANY), so the drain needs it; every other tag leaves 0.
 * The shell is single-threaded, so one cell is race-free. */
static uint64_t sh_http_reply2;
/* The request is small and built once per run, so it gets a static buffer (the
 * shell's stack frame is tiny). The RESPONSE is never buffered: it is streamed
 * straight out of the granted frame, because the whole ELF must fit the
 * kernel's 32-page user window - a 4 KiB response buffer pushed the .bss
 * segment past it and the image stopped loading (V2_ERR_OVERFLOW at spawn). */
static uint8_t sh_http_req[SH_HTTP_MAX_REQ];

#endif /* SHELL_HTTP_STATE_H */
