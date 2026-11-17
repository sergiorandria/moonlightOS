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

/* sh_feed rejects a chunk longer than 16 bytes (the shell_tty loop reads
 * 16-byte chunks), so a command is fed the way the TTY feeds it. */
static int feed_line(const char *s)
{
    int n = (int)strlen(s), off = 0, r = 0;
    while (off < n)
    {
        int k = n - off;
        if (k > 16)
            k = 16;
        r = sh_feed(s + off, k);
        off += k;
    }
    return r;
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

    /* `write`: overwrite, escape expansion, hex payload, append. This is the
     * contract the GUI editor's save path depends on, so it is pinned here
     * (file size + exact bytes, not just the acknowledgement line). */
    {
        reset_out();
        CHECK(feed_line("write /w.txt hello world\n") == 1);
        CHECK(vfs_find("/w.txt") >= 0);
        CHECK(vfs_nodes[vfs_find("/w.txt")].size == 11);
        CHECK(strcmp(vfs_nodes[vfs_find("/w.txt")].data, "hello world") == 0);

        /* Quoted argument: spaces stay, \n becomes a real newline. */
        reset_out();
        CHECK(feed_line("write /w.txt \"a  b\\nc\"\n") == 1);
        {
            int idx = vfs_find("/w.txt");
            CHECK(idx >= 0 && vfs_nodes[idx].size == 6);
            CHECK(strcmp(vfs_nodes[idx].data, "a  b\nc") == 0);
        }

        /* -x: hex bytes, exact (newline and all), then -a appends. */
        reset_out();
        CHECK(feed_line("write -x /w.bin 41420a43\n") == 1);
        {
            int idx = vfs_find("/w.bin");
            CHECK(idx >= 0 && vfs_nodes[idx].size == 4);
            CHECK(strcmp(vfs_nodes[idx].data, "AB\nC") == 0);
        }
        reset_out();
        CHECK(feed_line("write -a -x /w.bin 44\n") == 1);
        {
            int idx = vfs_find("/w.bin");
            CHECK(idx >= 0 && vfs_nodes[idx].size == 5);
            CHECK(strcmp(vfs_nodes[idx].data, "AB\nCD") == 0);
        }
        /* A malformed payload is refused and leaves the file intact. */
        reset_out();
        CHECK(feed_line("write -x /w.bin 4G\n") == 1);
        CHECK(strstr(test_out, "invalid hex") != (char *)0);
        CHECK(vfs_nodes[vfs_find("/w.bin")].size == 5);
        /* -a on a fresh path creates it. */
        reset_out();
        CHECK(feed_line("write -a /w2.txt x\n") == 1);
        CHECK(vfs_nodes[vfs_find("/w2.txt")].size == 1);
    }

    /* `exit`/`quit` must really leave: the builtin sets the flag the TTY
     * loop checks after every command. The loop itself is target-only, so
     * the flag is what a host test can pin. */
    reset_out();
    CHECK(sh_exit_requested == 0);
    CHECK(feed_line("exit\n") == 1);
    CHECK(sh_exit_requested == 1);
    CHECK(strstr(test_out, "Goodbye!") != (char *)0);
    sh_exit_requested = 0;
    reset_out();
    CHECK(feed_line("quit\n") == 1);
    CHECK(sh_exit_requested == 1);
    sh_exit_requested = 0;

    /* Inside a sourced script the same word ends the script: `source`
     * consumes the request, so the session keeps going. */
    reset_out();
    CHECK(feed_line("write /s.sh exit\n") == 1);
    reset_out();
    CHECK(feed_line("source /s.sh\n") == 1);
    CHECK(sh_exit_requested == 0);
    CHECK(strstr(test_out, "Goodbye!") != (char *)0);

    printf("PASS: test_shell_feed\n");
    return 0;
}
