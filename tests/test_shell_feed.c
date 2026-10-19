/*
 * test_shell_feed.c - KATs for sh_feed line assembly in the shipping shell.
 *
 * sh_feed lives in userspace/sh/shell_core.h (the engine moonsh.elf is built
 * from). These cases were ported from the retired tests/test_shell_vfs.c,
 * which exercised the same helper against the dead userspace/sh/shell.c and
 * segfaulted after that engine was retired. Keeping them here means the
 * chunked-line path the shell_tty loop depends on stays covered.
 */

#include <stdio.h>
#include <string.h>

static char test_out[8192];
static int test_out_len = 0;

void shell_platform_write(const char *s, int len)
{
    for (int i = 0; i < len; i++)
    {
        if (test_out_len < (int)sizeof(test_out) - 1)
        {
            test_out[test_out_len++] = s[i];
        }
    }
    test_out[test_out_len] = '\0';
}

int moonlight_putc(char c)
{
    shell_platform_write(&c, 1);
    return (int)(unsigned char)c;
}

int moonlight_yield(void)
{
    return 0;
}

#include "../userspace/sh/shell_core.h"

#define CHECK(c)                                    \
    do                                              \
    {                                               \
        if (!(c))                                   \
        {                                           \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            return 1;                               \
        }                                           \
    } while (0)

static void reset_out(void)
{
    test_out_len = 0;
    test_out[0] = '\0';
}

int main(void)
{
    /* A complete line dispatches once. */
    reset_out();
    CHECK(sh_feed("help\n", 5) == 1);

    /* A line split across chunks is reassembled before dispatch. */
    reset_out();
    CHECK(sh_feed("ec", 2) == 0);
    CHECK(sh_feed("ho hi\n", 6) == 1);
    CHECK(strstr(test_out, "hi") != (char *)0);

    /* Empty chunk is a no-op. */
    CHECK(sh_feed("", 0) == 0);

    /* Oversized chunk and NULL chunk are rejected. */
    CHECK(sh_feed("0123456789ABCDEFx", 17) == -1);
    CHECK(sh_feed((const char *)0, 1) == -1);

    /* An unterminated line that fills the buffer drops + resets, fail-closed. */
    {
        int k, r = 0;
        reset_out();
        for (k = 0; k < 7; k++) /* bound: 7 */
        {
            r = sh_feed("0123456789ABCDEF", 16);
        }
        CHECK(r == 0);
        CHECK(sh_feed("0123456789ABCDEF", 16) == -1); /* 128th byte trips */
        CHECK(sh_feed("ok\n", 3) == 1);               /* reset worked, dispatch ok */
    }

    printf("PASS: test_shell_feed\n");
    return 0;
}
