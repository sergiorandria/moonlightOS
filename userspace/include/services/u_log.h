/* u_log.h - compartment log policy: what the serial terminal shows.
 *
 * The serial console is the OS's log, and a log that repeats every action is
 * unreadable: a keystroke printed one line, a forwarded frame printed one
 * line, a save printed two. This header is the one place that decides what
 * reaches the UART, so the terminal reads like dmesg - bring-up notes and
 * warnings - instead of a trace of everything the system did.
 *
 * Levels (a line prints when its level <= u_log_level):
 *   U_LOG_ERR   a failure the operator must see            (never gated)
 *   U_LOG_WARN  a degraded path, a fault, a denial         (never gated)
 *   U_LOG_INFO  bring-up: "service up", concrete detail     (default ceiling)
 *   U_LOG_DBG   per-event trace: one per key, one per frame (off by default)
 *
 * The lowest ceiling u_log_set_level() accepts is U_LOG_WARN: a compartment
 * can hide its bring-up notes, never its faults.
 *
 * Rules of thumb, so the two do not drift:
 *   - printed once while the system comes up        -> u_log_info / u_puts
 *   - printed once per user action or per packet    -> u_log_dbg
 *   - printed once per boot because a smoke gate greps it -> u_log_once
 *
 * u_log_once ignores the level on purpose: readiness markers are the tests'
 * only channel to the compartment, they fire at most once, and a gate that
 * silently stopped matching would be a false PASS. Everything that repeats
 * must be u_log_dbg.
 *
 * Per-TU state: a compartment builds from one TU (gui_hw.c, net/v2_main.c,
 * ...), and each TU that includes this header gets its own ceiling. That is
 * deliberate - a header cannot own a global in a -nostdlib ELF without a
 * linker symbol - and it means u_log_set_level() only speaks for the TU that
 * calls it. Nothing lowers the level today; the setter exists so a debug
 * build (or a future `dmesg -v`) can raise the ceiling per compartment
 * without touching a single call site.
 *
 * The sink is U_LOG_PUTS(s). It defaults to the u_puts the compartment
 * already has (v2_uabi.h's static inline, or net's own freestanding copy),
 * and a host test overrides it to capture output in a buffer. Include this
 * header AFTER u_puts is declared.
 */
#ifndef V2_U_LOG_H
#define V2_U_LOG_H

#define U_LOG_ERR 0
#define U_LOG_WARN 1
#define U_LOG_INFO 2
#define U_LOG_DBG 3

/* Default ceiling: INFO. A boot prints everything it says, and any line
 * demoted to DBG stays dark unless the level is raised. */
#ifndef U_LOG_DEFAULT_LEVEL
#define U_LOG_DEFAULT_LEVEL U_LOG_INFO
#endif

#ifndef U_LOG_PUTS
#define U_LOG_PUTS(s) u_puts(s)
#endif

static int u_log_level = U_LOG_DEFAULT_LEVEL;

/* The ceiling never drops below WARN. Warnings and errors are the reason the
 * terminal exists (a fault, a denial, a degraded path), so no compartment can
 * silence them by lowering its own level - the quietest log still says what
 * went wrong. */
static inline void u_log_set_level(int level)
{
    u_log_level = level < U_LOG_WARN ? U_LOG_WARN : level;
}

static inline int u_log_level_get(void)
{
    return u_log_level;
}

static inline void u_log_puts(int level, const char *s)
{
    if (level <= u_log_level)
        U_LOG_PUTS(s);
}

static inline void u_log_dbg(const char *s)
{
    u_log_puts(U_LOG_DBG, s);
}

static inline void u_log_info(const char *s)
{
    u_log_puts(U_LOG_INFO, s);
}

static inline void u_log_warn(const char *s)
{
    u_log_puts(U_LOG_WARN, s);
}

static inline void u_log_err(const char *s)
{
    u_log_puts(U_LOG_ERR, s);
}

/* One line per boot, whatever the level: a readiness marker a gate greps.
 * `seen` is the caller's own flag, so the marker and its storage sit at the
 * one call site that owns them. */
static inline void u_log_once(int *seen, const char *s)
{
    if (*seen)
        return;
    *seen = 1;
    U_LOG_PUTS(s);
}

#endif /* V2_U_LOG_H */
