/* fuzz_shell_feed.c - adversarial byte streams into the shipping
 * shell's line assembly (sh_feed in userspace/sh/shell_core.h, the
 * same engine moonsh.elf is built from; stubs mirror
 * test_shell_feed.c). sh_feed rejects chunks > 16 bytes (the TTY
 * loop's read size), so fuzzing respects that contract and varies
 * chunk splits of one stream. Property: survival under ASan plus
 * bounded output - the stub caps capture at 8192 bytes, and any
 * write past test_out trips the sanitizer directly.
 *
 * Streams mix real command bytes with control bytes (CR, BS, DEL,
 * ESC sequences, Ctrl-C/U/W), NULs, and overlong lines, because the
 * line editor's erase/kill/escape handling is where length bugs
 * would live.
 */
#include <stdio.h>
#include <stdlib.h>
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

static uint32_t rng_state = 0x5EED1234u;
static uint32_t rng_next(void)
{
    rng_state = rng_state * 1103515245u + 12345u;
    return rng_state >> 8;
}

static const char atoms[] = {
    'l', 's', '\n', '\r', 'h', 'e', 'l', 'p', ' ', '-', '/', 0x7f, 0x08,
    0x03, 0x15, 0x17, 0x1b, '[', 'A', 0x00, (char)0xFF, '\t', '"', '\'', ';',
    '|', '>', '$', '(', ')', '\\', 'x',
};
#define NATOMS (sizeof(atoms) / sizeof(atoms[0]))

int main(void)
{
    /* Anchor: a real command through the real path must produce the
     * prompt machinery's output (non-empty), proving the harness is
     * wired to the shipping engine and not a vacuous stub. */
    test_out_len = 0;
    test_out[0] = '\0';
    {
        const char *s = "help\n";
        unsigned off = 0;
        while (off < 5u)
        {
            unsigned k = 5u - off;
            if (k > 16u)
                k = 16u;
            (void)sh_feed(s + off, k);
            off += k;
        }
    }
    if (test_out_len == 0)
    {
        printf("FAIL: anchor produced no output (harness unwired)\n");
        return 1;
    }

    for (unsigned iter = 0; iter < 4000u; iter++)
    {
        unsigned stream_len = 1u + rng_next() % 600u;
        char stream[640];
        unsigned off = 0;
        test_out_len = 0;
        test_out[0] = '\0';
        for (unsigned k = 0; k < stream_len; k++) /* bound: stream_len <= 600 */
        {
            uint32_t r = rng_next();
            stream[k] = atoms[r % NATOMS];
        }
        /* "help\n" spliced in periodically so complete lines execute. */
        if ((iter % 7u) == 0u && stream_len > 16u)
            memcpy(stream + 8, "help\n", 5);
        while (off < stream_len)
        {
            unsigned k = 1u + rng_next() % 16u; /* TTY chunk contract */
            if (k > stream_len - off)
                k = stream_len - off;
            (void)sh_feed(stream + off, k);
            off += k;
        }
        if (test_out_len < 0 || test_out_len >= (int)sizeof(test_out))
        {
            printf("FAIL: output capture out of bounds len=%d\n", test_out_len);
            return 1;
        }
    }

    printf("fuzz_shell_feed: PASS (anchor + 4000 streams, seeded)\n");
    return 0;
}
