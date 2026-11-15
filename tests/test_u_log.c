/*
 * test_u_log.c - KATs for the compartment log policy (services/u_log.h).
 *
 * The serial console is the OS's log, so what reaches it is a contract: a
 * boot note prints, a per-event trace does not, a warning always does, and a
 * readiness marker a smoke gate greps prints exactly once. This test drives
 * the REAL header (U_LOG_PUTS redirected to a buffer), never a copy of it.
 */
#include <stdio.h>
#include <string.h>

static char out[1024];
static int out_len;

static void capture(const char *s)
{
    int n = (int)strlen(s);
    if (out_len + n >= (int)sizeof(out))
        n = (int)sizeof(out) - 1 - out_len;
    memcpy(out + out_len, s, (size_t)n);
    out_len += n;
    out[out_len] = '\0';
}

/* The header's sink is a macro, so it can be pointed at any writer. */
#define U_LOG_PUTS(s) capture(s)
#include "../userspace/include/services/u_log.h"

#define CHECK(c)                                        \
    do                                                  \
    {                                                   \
        if (!(c))                                       \
        {                                               \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            return 1;                                   \
        }                                               \
    } while (0)

static void reset(void)
{
    out_len = 0;
    out[0] = '\0';
}

int main(void)
{
    /* Default ceiling is INFO: bring-up prints, per-event trace does not. */
    CHECK(u_log_level_get() == U_LOG_INFO);

    reset();
    u_log_info("boot\n");
    u_log_dbg("per key\n");
    CHECK(strcmp(out, "boot\n") == 0);

    /* Warnings and errors are never gated, at any ceiling. */
    reset();
    u_log_set_level(U_LOG_ERR);
    u_log_info("hidden\n");
    u_log_dbg("hidden\n");
    u_log_warn("warn survives\n");
    u_log_err("err survives\n");
    CHECK(strcmp(out, "warn survives\nerr survives\n") == 0);

    /* Raising the ceiling is the debug path: the same call sites light up
     * again with no source change. */
    reset();
    u_log_set_level(U_LOG_DBG);
    u_log_dbg("trace\n");
    CHECK(strcmp(out, "trace\n") == 0);

    /* A readiness marker prints once and ignores the ceiling: a quiet boot
     * must still produce the line a gate greps for, and it must not repeat
     * on every later event. */
    reset();
    {
        int seen = 0;
        u_log_set_level(U_LOG_ERR);
        u_log_once(&seen, "GUI: KEY\n");
        u_log_once(&seen, "GUI: KEY\n");
        u_log_once(&seen, "GUI: KEY\n");
        CHECK(seen == 1);
        CHECK(strcmp(out, "GUI: KEY\n") == 0);
    }

    /* Two markers keep independent flags. */
    reset();
    {
        int a = 0, b = 0;
        u_log_once(&a, "A\n");
        u_log_once(&b, "B\n");
        u_log_once(&a, "A\n");
        CHECK(strcmp(out, "A\nB\n") == 0);
    }

    printf("PASS: test_u_log\n");
    return 0;
}
