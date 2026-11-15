/*
 * test_shell_pkg.c - package manager (`pkg`) against the shipping shell.
 *
 * shell_pkg.h is compiled into moonsh.elf, so these cases run the real
 * dispatcher: they go through `pkg ...` lines (builtin lookup, install,
 * database, command resolution) rather than calling the helpers directly.
 * The seeded /repo/hello.pkg from shell_vfs.h is the fixture.
 *
 * Pinned contract:
 *   - `pkg avail` lists repo packages, `pkg install` copies their payload;
 *   - an installed command runs by sourcing /pkg/bin/<name>;
 *   - `pkg list` / `pkg files` / `pkg remove` manage the db and the nodes;
 *   - a manifest that tries to escape /pkg (.., relative, /etc) is rejected
 *     and installs NOTHING;
 *   - reinstalling without a remove is refused (no duplicate db rows).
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
            test_out[test_out_len++] = s[i];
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

#define CHECK(c)                                       \
    do                                                 \
    {                                                  \
        if (!(c))                                      \
        {                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            return 1;                                  \
        }                                              \
    } while (0)

static void reset_out(void)
{
    test_out_len = 0;
    test_out[0] = '\0';
}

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

/* Write a repo manifest straight into the VFS (what a downloaded package
 * would be). */
static void put_repo(const char *file, const char *body)
{
    int idx = vfs_find(file);
    if (idx < 0)
        idx = vfs_create_node(file, 0);
    if (idx >= 0)
        vfs_write_file(idx, body, (int)strlen(body), 0);
}

int main(void)
{
    vfs_init();

    /* 1. The seeded repo is visible and describes itself. */
    reset_out();
    CHECK(feed_line("pkg avail\n") == 1);
    CHECK(strstr(test_out, "hello") != (char *)0);

    reset_out();
    CHECK(feed_line("pkg info hello\n") == 1);
    CHECK(strstr(test_out, "version:  1.0") != (char *)0);
    CHECK(strstr(test_out, "greet from an installed package") != (char *)0);
    CHECK(strstr(test_out, "/pkg/bin/hello") != (char *)0);
    CHECK(strstr(test_out, "2 file(s)") != (char *)0);

    /* 2. Nothing installed yet. */
    reset_out();
    CHECK(feed_line("pkg list\n") == 1);
    CHECK(strstr(test_out, "nothing installed") != (char *)0);
    CHECK(vfs_find("/pkg/bin/hello") < 0);

    /* 3. Install: both payload files appear with exactly their bodies. */
    reset_out();
    CHECK(feed_line("pkg install hello\n") == 1);
    CHECK(strstr(test_out, "installed hello 1.0 (2 files)") != (char *)0);
    {
        static const char body[] = "echo hello from the hello package\n";
        static const char data[] = "installed by pkg 1.0\n";
        int idx = vfs_find("/pkg/bin/hello");
        CHECK(idx >= 0);
        CHECK(vfs_nodes[idx].size == strlen(body));
        CHECK(strcmp(vfs_nodes[idx].data, body) == 0);
        idx = vfs_find("/pkg/share/hello.txt");
        CHECK(idx >= 0);
        CHECK(vfs_nodes[idx].size == strlen(data));
        CHECK(strcmp(vfs_nodes[idx].data, data) == 0);
    }

    /* 4. The installed command runs: sourcing a non-builtin name. */
    reset_out();
    CHECK(feed_line("pkg list\n") == 1);
    CHECK(strstr(test_out, "hello 1.0") != (char *)0);
    reset_out();
    CHECK(feed_line("pkg files hello\n") == 1);
    CHECK(strstr(test_out, "/pkg/bin/hello") != (char *)0);
    CHECK(strstr(test_out, "/pkg/share/hello.txt") != (char *)0);

    reset_out();
    CHECK(feed_line("hello\n") == 1);
    CHECK(strstr(test_out, "hello from the hello package") != (char *)0);
    reset_out();
    CHECK(feed_line("hello\n") == 1); /* and the script output is the command's */

    /* 5. Reinstall is refused instead of duplicating db rows. */
    reset_out();
    CHECK(feed_line("pkg install hello\n") == 1);
    CHECK(strstr(test_out, "already installed") != (char *)0);

    /* 6. A hostile manifest is rejected before anything is created. */
    put_repo("/repo/evil.pkg",
             "NAME evil\n"
             "FILE /pkg/../../etc/passwd\n"
             "pwned\n");
    reset_out();
    CHECK(feed_line("pkg install evil\n") == 1);
    CHECK(strstr(test_out, "bad FILE path") != (char *)0);
    CHECK(vfs_find("/etc/passwd") < 0);

    put_repo("/repo/rel.pkg",
             "NAME rel\n"
             "FILE /etc/os-release\n"
             "pwned\n");
    reset_out();
    CHECK(feed_line("pkg install rel\n") == 1);
    CHECK(strstr(test_out, "bad FILE path") != (char *)0);

    /* A manifest with no NAME is refused, and so is one with no payload. */
    put_repo("/repo/noname.pkg", "FILE /pkg/bin/x\necho x\n");
    reset_out();
    CHECK(feed_line("pkg install noname\n") == 1);
    CHECK(strstr(test_out, "no NAME line") != (char *)0);
    CHECK(vfs_find("/pkg/bin/x") < 0);

    put_repo("/repo/empty.pkg", "NAME empty\nVERSION 0.1\n");
    reset_out();
    CHECK(feed_line("pkg install empty\n") == 1);
    CHECK(strstr(test_out, "no FILE sections") != (char *)0);

    /* Blank lines and '#' inside a body are payload, not headers. */
    put_repo("/repo/script.pkg",
             "NAME script\n"
             "FILE /pkg/bin/twoline\n"
             "# comment line stays\n"
             "\n"
             "echo two\n");
    reset_out();
    CHECK(feed_line("pkg install script\n") == 1);
    {
        int idx = vfs_find("/pkg/bin/twoline");
        CHECK(idx >= 0);
        CHECK(strcmp(vfs_nodes[idx].data, "# comment line stays\n\necho two\n") == 0);
    }
    reset_out();
    CHECK(feed_line("twoline\n") == 1);
    CHECK(strstr(test_out, "two") != (char *)0);

    /* 7. Remove deletes the files, the db rows and the command. */
    reset_out();
    CHECK(feed_line("pkg remove hello\n") == 1);
    CHECK(strstr(test_out, "removed hello") != (char *)0);
    CHECK(vfs_find("/pkg/bin/hello") < 0);
    CHECK(vfs_find("/pkg/share/hello.txt") < 0);
    reset_out();
    CHECK(feed_line("pkg files hello\n") == 1);
    CHECK(strstr(test_out, "not installed") != (char *)0);
    reset_out();
    CHECK(feed_line("hello\n") == 1); /* now an unknown command again */
    CHECK(strstr(test_out, "unknown command") != (char *)0);

    /* Reinstalling after a remove works and does not duplicate rows. */
    reset_out();
    CHECK(feed_line("pkg install hello\n") == 1);
    CHECK(vfs_find("/pkg/bin/hello") >= 0);
    {
        /* One record per file, and no stale row from the first install
         * (the "script" package installed above also has a record). */
        int idx = vfs_find("/pkg/db");
        int rows = 0;
        char *line;
        CHECK(idx >= 0);
        line = vfs_nodes[idx].data;
        while (*line)
        {
            char *end = line;
            while (*end && *end != '\n')
                end++;
            if (vfs_strncmp(line, "hello ", 6) == 0)
                rows++;
            line = *end ? end + 1 : end;
        }
        CHECK(rows == 2);
    }

    /* 8. Bad input never reaches the VFS. */
    reset_out();
    CHECK(feed_line("pkg install nosuch\n") == 1);
    CHECK(strstr(test_out, "no such package") != (char *)0);
    reset_out();
    CHECK(feed_line("pkg install ../repo/hello\n") == 1);
    CHECK(strstr(test_out, "bad package name") != (char *)0);
    reset_out();
    CHECK(feed_line("pkg bogus\n") == 1);
    CHECK(strstr(test_out, "usage: pkg") != (char *)0);

    printf("PASS: test_shell_pkg\n");
    return 0;
}
