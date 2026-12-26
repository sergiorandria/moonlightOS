/*
 * shell_core.h - Production Minimal Shell Engine for moonsh (BusyBox style)
 *
 * Implements:
 * - 50+ built-in applets
 * - Embedded in-memory VFS with dynamic /proc filesystem
 * - Command sequence chaining (';'), pipes ('|'), output redirection ('>', '>>')
 * - Variable expansion ($?, $$, $USER, $HOSTNAME, $PWD, custom vars)
 * - Single/double quotes and escape sequence parsing
 * - Command history with expansion (!!, !n)
 * - Aliasing (alias, unalias)
 * - Expression evaluation (calc, expr, test, [)
 * - Zero dynamic heap allocation, fully freestanding rv64 & host compatible
 */

#ifndef SHELL_CORE_H
#define SHELL_CORE_H

#include "shell_binfs.h"
#include "shell_expr.h"
#include "shell_vfs.h"
#include <stddef.h>
#include <stdint.h>

#define SHELL_LINE_MAX 128
#define SHELL_ARGS_MAX 16
#define SHELL_HIST_MAX 8
#define SHELL_ENV_MAX 12
#define SHELL_ALIAS_MAX 12
#define SHELL_PIPE_MAX 1024

/* Weak kernel hooks for target builds */
__attribute__((weak)) int moonsh_kbd_status(char *buf, unsigned len);
__attribute__((weak)) void moonsh_system_reset(int do_reset);
/* Raw V2_INVOKE escape hatch (lib/moonlight.c moonlight_invoke, forwarded by
 * sh/shell_invoke.c). Weak for the same reason as the hooks around it: the
 * host-sim builds have no kernel, so `linux` reports that instead of linking
 * a symbol that cannot exist there. */
__attribute__((weak)) long moonsh_invoke(uint32_t op, long a1, long a2, long a3);
/* INVOKE sub-ops the shell issues by number (mirror kernel/kinternal.h;
 * shell_core.h stays includable without kernel headers). */
#define SH_INV_TIMEBASE 22u /* rdtime Hz */
#define SH_INV_RESPAWN 24u  /* reclaim + respawn supervised tid */
__attribute__((weak)) void moonsh_console_clear(void);
__attribute__((weak)) int moonsh_console_mode(void);
__attribute__((weak)) int moonsh_ps_line(char *buf, unsigned len, unsigned *cursor);
__attribute__((weak)) int moonsh_mem_status(char *buf, unsigned len);
__attribute__((weak)) int moonsh_dmesg(char *buf, unsigned len);
__attribute__((weak)) int moonsh_ipc_status(char *buf, unsigned len);
__attribute__((weak)) int moonsh_kill_tid(long tid, int op);
__attribute__((weak)) int moonsh_nice_tid(long tid, int prio);

/* Weak VFS legacy hooks (for backward compatibility) */
__attribute__((weak)) int vfs_create_legacy(unsigned caller, const char *name, unsigned cap,
                                            unsigned size, unsigned short color,
                                            unsigned short omode);
__attribute__((weak)) int vfs_open_legacy(unsigned caller, const char *name, unsigned rights);
__attribute__((weak)) int vfs_read_legacy(unsigned caller, int fd, void *buf, unsigned long len);
__attribute__((weak)) int vfs_write_legacy(unsigned caller, int fd, const void *buf,
                                           unsigned long len);
__attribute__((weak)) int vfs_close_legacy(unsigned caller, int fd);
__attribute__((weak)) int vfs_unlink_legacy(unsigned caller, const char *name);

/* External character output sink. Defined by host test or tty driver */
extern int moonlight_putc(char c);
extern int moonlight_yield(void);

/* Output redirection target */
typedef enum
{
    OUT_TTY = 0,
    OUT_BUFFER,
    OUT_VFS_FILE
} out_mode_t;

typedef struct
{
    out_mode_t mode;
    char *buf;
    int buf_pos;
    int buf_max;
    int vfs_fd;
    int append;
} shell_out_t;

static shell_out_t sh_out_active;
static char sh_pipe_buffer[SHELL_PIPE_MAX];
static char sh_pipe_buffer2[SHELL_PIPE_MAX];
static int sh_pipe_len = 0;
static const char *sh_stdin_data = NULL;
static int sh_stdin_pos = 0;
static int sh_stdin_len = 0;

/* Platform output hooks */
extern void shell_platform_write(const char *s, int len);

/* noinline on clang only: GCC rejects `inline` + `noinline`.  The target
 * build (clang) needs it so the output primitives are emitted once instead
 * of inlined into hundreds of call sites — that inlining cost ~23 KiB of
 * .text and the user image window is a hard 32 pages. */
#ifdef __clang__
#define SH_NOINLINE __attribute__((noinline))
#else
#define SH_NOINLINE
#endif

/* Output primitives */
static inline SH_NOINLINE void sh_putc(char c)
{
    if (sh_out_active.mode == OUT_TTY)
    {
        shell_platform_write(&c, 1);
    }
    else if (sh_out_active.mode == OUT_BUFFER)
    {
        if (sh_out_active.buf && sh_out_active.buf_pos < sh_out_active.buf_max - 1)
        {
            sh_out_active.buf[sh_out_active.buf_pos++] = c;
            sh_out_active.buf[sh_out_active.buf_pos] = '\0';
        }
    }
    else if (sh_out_active.mode == OUT_VFS_FILE)
    {
        if (sh_out_active.vfs_fd >= 0)
        {
            vfs_write_file(sh_out_active.vfs_fd, &c, 1, 1);
        }
    }
}

static inline SH_NOINLINE void sh_puts(const char *s)
{
    if (!s)
        return;
    if (sh_out_active.mode == OUT_TTY)
    {
        shell_platform_write(s, vfs_strlen(s));
    }
    else
    {
        while (*s)
            sh_putc(*s++);
    }
}

static inline void sh_print_ulong(unsigned long v)
{
    char buf[24];
    int i = 0;
    if (v == 0)
    {
        sh_putc('0');
        return;
    }
    while (v > 0 && i < 23)
    {
        buf[i++] = '0' + (v % 10);
        v /= 10;
    }
    while (i-- > 0)
        sh_putc(buf[i]);
}

static inline void sh_print_long(long v)
{
    if (v < 0)
    {
        sh_putc('-');
        sh_print_ulong((unsigned long)(-v));
    }
    else
    {
        sh_print_ulong((unsigned long)v);
    }
}

static inline void sh_print_hex(unsigned long v, int width)
{
    for (int i = width - 1; i >= 0; i--)
    {
        unsigned d = (v >> (i * 4)) & 0xF;
        sh_putc(d < 10 ? (char)('0' + d) : (char)('a' + d - 10));
    }
}

/* --- Buffer-oriented number formatting (printf, sort -n, ...) -----------
 * Render into a caller buffer and return the length. Kept separate from the
 * sh_print_* family so a field can be measured before it is padded.
 *
 * noinline: these are called from several printf specifier arms; inlining
 * each copy costs several KiB of .text and the user image window is a hard
 * 32 pages. */
static inline SH_NOINLINE int sh_fmt_ulong(char *buf, unsigned long v)
{
    char tmp[24];
    int n = 0, i = 0;
    if (v == 0)
        tmp[n++] = '0';
    while (v > 0 && n < 23)
    {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (n > 0)
        buf[i++] = tmp[--n];
    buf[i] = '\0';
    return i;
}

static inline SH_NOINLINE int sh_fmt_long(char *buf, long v)
{
    int i = 0;
    unsigned long u;
    if (v < 0)
    {
        buf[i++] = '-';
        u = (unsigned long)(-(v + 1)) + 1ul;
    }
    else
    {
        u = (unsigned long)v;
    }
    return i + sh_fmt_ulong(buf + i, u);
}

static inline SH_NOINLINE int sh_fmt_hex(char *buf, unsigned long v, int upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[17];
    int n = 0, i = 0;
    if (v == 0)
        tmp[n++] = '0';
    while (v > 0 && n < 16)
    {
        tmp[n++] = digits[v & 0xFu];
        v >>= 4;
    }
    while (n > 0)
        buf[i++] = tmp[--n];
    buf[i] = '\0';
    return i;
}

/* Emit `s` (length `len`) in a field of `width`, honouring printf's '-'
 * (left align) and '0' (zero pad) flags.  A leading sign stays left of the
 * zero padding. */
static inline SH_NOINLINE void sh_emit_field(const char *s, int len, int width, int left, int zero)
{
    int pad = width > len ? width - len : 0;
    int sign = (len > 0 && (s[0] == '-' || s[0] == '+')) ? 1 : 0;
    if (left)
    {
        for (int i = 0; i < len; i++)
            sh_putc(s[i]);
        for (int i = 0; i < pad; i++)
            sh_putc(' ');
        return;
    }
    if (sign)
        sh_putc(s[0]);
    char pc = zero ? '0' : ' ';
    for (int i = 0; i < pad; i++)
        sh_putc(pc);
    for (int i = sign; i < len; i++)
        sh_putc(s[i]);
}

static inline void sh_print_size(uint32_t bytes)
{
    if (bytes < 1024)
    {
        sh_print_ulong(bytes);
        sh_putc('B');
    }
    else if (bytes < 1024 * 1024)
    {
        sh_print_ulong(bytes / 1024);
        sh_putc('.');
        sh_print_ulong((bytes % 1024) * 10 / 1024);
        sh_putc('K');
    }
    else
    {
        sh_print_ulong(bytes / (1024 * 1024));
        sh_putc('.');
        sh_print_ulong(((bytes % (1024 * 1024)) * 10) / (1024 * 1024));
        sh_putc('M');
    }
}

/* Classic hexdump */
static inline void sh_hexdump(const char *data, int len)
{
    int off = 0;
    while (off < len)
    {
        int row = len - off > 16 ? 16 : len - off;
        sh_print_hex((unsigned long)off, 4);
        sh_puts(": ");
        for (int i = 0; i < 16; i++)
        {
            if (i < row)
            {
                sh_print_hex((unsigned char)data[off + i], 2);
            }
            else
            {
                sh_puts("  ");
            }
            sh_putc(i == 7 ? '-' : ' ');
        }
        sh_puts(" |");
        for (int i = 0; i < row; i++)
        {
            char c = data[off + i];
            sh_putc(c >= 0x20 && c < 0x7f ? c : '.');
        }
        sh_puts("|\n");
        off += row;
    }
}

/* Base64 encoding / decoding table */
static const char b64_table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static inline int sh_base64_encode(const char *src, int len, char *out, int max_out)
{
    int i = 0, j = 0;
    while (i < len && j < max_out - 4)
    {
        uint32_t a = (unsigned char)src[i++];
        uint32_t b = i < len ? (unsigned char)src[i++] : 0;
        uint32_t c = i < len ? (unsigned char)src[i++] : 0;
        uint32_t triple = (a << 16) | (b << 8) | c;

        out[j++] = b64_table[(triple >> 18) & 0x3F];
        out[j++] = b64_table[(triple >> 12) & 0x3F];
        out[j++] = (i > len + 1) ? '=' : b64_table[(triple >> 6) & 0x3F];
        out[j++] = (i > len) ? '=' : b64_table[triple & 0x3F];
    }
    out[j] = '\0';
    return j;
}

static inline int sh_b64_val(char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

static inline int sh_base64_decode(const char *src, int len, char *out, int max_out)
{
    int i = 0, j = 0;
    while (i < len && j < max_out - 3)
    {
        while (i < len && (src[i] == ' ' || src[i] == '\n' || src[i] == '\r'))
            i++;
        if (i >= len)
            break;
        int a = sh_b64_val(src[i++]);
        int b = i < len ? sh_b64_val(src[i++]) : -1;
        int c = i < len ? sh_b64_val(src[i++]) : -1;
        int d = i < len ? sh_b64_val(src[i++]) : -1;
        if (a < 0 || b < 0)
            break;

        out[j++] = (char)((a << 2) | (b >> 4));
        if (c >= 0 && j < max_out)
            out[j++] = (char)(((b & 0xF) << 4) | (c >> 2));
        if (d >= 0 && j < max_out)
            out[j++] = (char)(((c & 0x3) << 6) | d);
    }
    out[j] = '\0';
    return j;
}

/* IEEE 802.3 CRC-32 calculation */
static inline uint32_t sh_crc32(const char *data, int len)
{
    uint32_t crc = 0xFFFFFFFF;
    for (int i = 0; i < len; i++)
    {
        uint8_t byte = (uint8_t)data[i];
        crc ^= byte;
        for (int j = 0; j < 8; j++)
        {
            uint32_t mask = -(crc & 1);
            crc = (crc >> 1) ^ (0xEDB88320 & mask);
        }
    }
    return ~crc;
}

/* Shell environment variables and working directory */
typedef struct
{
    char name[32];
    char val[64];
    int in_use;
} shell_env_t;

typedef struct
{
    char name[32];
    char val[64];
    int in_use;
} shell_alias_t;

static shell_env_t sh_envs[SHELL_ENV_MAX];
static shell_alias_t sh_aliases[SHELL_ALIAS_MAX];
static char sh_cwd[VFS_PATH_MAX] = "/";
static int sh_last_status = 0;
/* `exit`/`quit` leave the shell instead of only printing a farewell. The
 * TTY loop (shell_tty.c) checks this after every command and terminates the
 * thread; a `source` script consumes it at its own level, so an exit in a
 * script ends the script rather than the session. */
static int sh_exit_requested = 0;

static inline void sh_env_init(void)
{
    for (int i = 0; i < SHELL_ENV_MAX; i++)
        sh_envs[i].in_use = 0;
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
        sh_aliases[i].in_use = 0;
}

static inline const char *sh_getenv(const char *name)
{
    if (!name)
        return "";
    if (vfs_strcmp(name, "?") == 0)
    {
        /* Full decimal exit status (not a single masked digit): callers
         * rely on $? to see the real code, e.g. 127 for an unknown
         * command. */
        static char sbuf[16];
        char tmp[12];
        int k = 0, n = 0;
        int v = sh_last_status;
        unsigned int u;
        if (v < 0)
        {
            sbuf[k++] = '-';
            u = (unsigned int)(-(v + 1)) + 1u; /* avoid -INT_MIN overflow */
        }
        else
        {
            u = (unsigned int)v;
        }
        if (u == 0)
            tmp[n++] = '0';
        while (u > 0 && n < 11)
        {
            tmp[n++] = (char)('0' + (u % 10u));
            u /= 10u;
        }
        while (n > 0)
            sbuf[k++] = tmp[--n];
        sbuf[k] = '\0';
        return sbuf;
    }
    if (vfs_strcmp(name, "$") == 0)
        return "1"; /* TID 1 */
    if (vfs_strcmp(name, "USER") == 0)
        return "root";
    if (vfs_strcmp(name, "HOSTNAME") == 0)
        return "moonlight";
    if (vfs_strcmp(name, "PWD") == 0)
        return sh_cwd;
    if (vfs_strcmp(name, "VERSION") == 0)
        return "0.3.0";
    if (vfs_strcmp(name, "ARCH") == 0)
        return "riscv64";

    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (sh_envs[i].in_use && vfs_strcmp(sh_envs[i].name, name) == 0)
        {
            return sh_envs[i].val;
        }
    }
    return "";
}

static inline void sh_setenv(const char *name, const char *val)
{
    if (!name || !*name)
        return;
    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (sh_envs[i].in_use && vfs_strcmp(sh_envs[i].name, name) == 0)
        {
            vfs_strcpy(sh_envs[i].val, val ? val : "", sizeof(sh_envs[i].val));
            return;
        }
    }
    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (!sh_envs[i].in_use)
        {
            sh_envs[i].in_use = 1;
            vfs_strcpy(sh_envs[i].name, name, sizeof(sh_envs[i].name));
            vfs_strcpy(sh_envs[i].val, val ? val : "", sizeof(sh_envs[i].val));
            return;
        }
    }
}

static inline void sh_unsetenv(const char *name)
{
    if (!name)
        return;
    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (sh_envs[i].in_use && vfs_strcmp(sh_envs[i].name, name) == 0)
        {
            sh_envs[i].in_use = 0;
            return;
        }
    }
}

static inline const char *sh_get_alias(const char *name)
{
    if (!name)
        return NULL;
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
    {
        if (sh_aliases[i].in_use && vfs_strcmp(sh_aliases[i].name, name) == 0)
        {
            return sh_aliases[i].val;
        }
    }
    return NULL;
}

static inline void sh_set_alias(const char *name, const char *val)
{
    if (!name || !*name)
        return;
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
    {
        if (sh_aliases[i].in_use && vfs_strcmp(sh_aliases[i].name, name) == 0)
        {
            vfs_strcpy(sh_aliases[i].val, val ? val : "", sizeof(sh_aliases[i].val));
            return;
        }
    }
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
    {
        if (!sh_aliases[i].in_use)
        {
            sh_aliases[i].in_use = 1;
            vfs_strcpy(sh_aliases[i].name, name, sizeof(sh_aliases[i].name));
            vfs_strcpy(sh_aliases[i].val, val ? val : "", sizeof(sh_aliases[i].val));
            return;
        }
    }
}

/* History */
static char sh_hist[SHELL_HIST_MAX][SHELL_LINE_MAX];
static int sh_hist_count = 0;
static unsigned long sh_stat_lines = 0;
static unsigned long sh_stat_chars = 0;

static inline void sh_history_add(const char *line)
{
    if (!line || *line == '\0')
        return;
    if (sh_hist_count > 0)
    {
        const char *prev = sh_hist[(sh_hist_count - 1) % SHELL_HIST_MAX];
        if (vfs_strcmp(line, prev) == 0)
            return;
    }
    if (sh_hist_count < 1000000)
        sh_hist_count++;
    if (sh_hist_count <= SHELL_HIST_MAX)
    {
        vfs_strcpy(sh_hist[sh_hist_count - 1], line, SHELL_LINE_MAX);
    }
    else
    {
        for (int i = 0; i < SHELL_HIST_MAX - 1; i++)
        {
            vfs_strcpy(sh_hist[i], sh_hist[i + 1], SHELL_LINE_MAX);
        }
        vfs_strcpy(sh_hist[SHELL_HIST_MAX - 1], line, SHELL_LINE_MAX);
    }
}

static inline const char *sh_history_get(int n)
{
    int entries = sh_hist_count < SHELL_HIST_MAX ? sh_hist_count : SHELL_HIST_MAX;
    if (n < 1 || n > entries)
        return NULL;
    return sh_hist[n - 1];
}

void shell_test_reset(void)
{
    for (int i = 0; i < SHELL_HIST_MAX; i++)
    {
        sh_hist[i][0] = '\0';
    }
    sh_hist_count = 0;
    sh_stat_lines = 0;
    sh_stat_chars = 0;
    sh_last_status = 0;
    sh_pipe_len = 0;
    vfs_strcpy(sh_cwd, "/", sizeof(sh_cwd));
    vfs_init();
    sh_env_init();
}

/* Variable expansion ($VAR and ${VAR}) */
static inline void sh_expand_vars(const char *in, char *out, int max_out)
{
    int i = 0, j = 0;
    int in_single = 0, in_double = 0;
    while (in[i] && j < max_out - 1)
    {
        char c = in[i];

        if (in_single)
        {
            out[j++] = in[i++];
            if (c == '\'')
                in_single = 0;
            continue;
        }
        if (c == '\'')
        {
            if (!in_double)
                in_single = 1; /* inside "..." a ' is literal */
            out[j++] = in[i++];
            continue;
        }
        if (c == '"')
        {
            in_double = !in_double;
            out[j++] = in[i++];
            continue;
        }
        if (c == '\\' && in[i + 1] && (in[i + 1] == '$' || in[i + 1] == '"' || in[i + 1] == '\'' ||
                                       in[i + 1] == '\\'))
        {
            out[j++] = in[i + 1]; /* \$ -> literal $, etc. */
            i += 2;
            continue;
        }
        if (c != '$')
        {
            out[j++] = in[i++];
            continue;
        }

        /* '$': expand (unquoted or inside "..."). */
        i++;
        char var_name[32];
        int vi = 0;
        int braced = 0;
        if (in[i] == '{')
        {
            braced = 1;
            i++;
        }

        if (in[i] == '?' || in[i] == '$')
        {
            var_name[vi++] = in[i++];
        }
        else
        {
            while (in[i] &&
                   ((in[i] >= 'a' && in[i] <= 'z') || (in[i] >= 'A' && in[i] <= 'Z') ||
                    (in[i] >= '0' && in[i] <= '9') || in[i] == '_') &&
                   vi < 31)
            {
                var_name[vi++] = in[i++];
            }
        }
        if (braced && in[i] == '}')
            i++;
        var_name[vi] = '\0';

        if (vi == 0 && !braced)
        {
            out[j++] = '$'; /* lone '$' (incl. unsupported $(( ))) stays literal */
            continue;
        }

        const char *val = sh_getenv(var_name);
        while (*val && j < max_out - 1)
        {
            out[j++] = *val++;
        }
    }
    out[j] = '\0';
}

/* Argument tokenizer supporting single/double quotes */
static inline int sh_tokenize(char *line, char **argv, int max_args)
{
    int argc = 0;
    char *p = line;

    while (*p && argc < max_args - 1)
    {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p || *p == '#')
            break; /* comment starts with # */

        char *token_start = p;
        char *write_p = p;
        char quote = 0;

        while (*p)
        {
            if (quote)
            {
                if (*p == quote)
                {
                    quote = 0;
                    p++;
                }
                else
                {
                    *write_p++ = *p++;
                }
            }
            else
            {
                if (*p == '\'' || *p == '\"')
                {
                    quote = *p++;
                }
                else if (*p == ' ' || *p == '\t')
                {
                    break;
                }
                else
                {
                    *write_p++ = *p++;
                }
            }
        }
        int had_more = (*p != '\0');
        *write_p = '\0';
        argv[argc++] = token_start;
        if (had_more)
            p++;
    }
    argv[argc] = NULL;
    return argc;
}

/* Forward declaration for recursive / script line execution */
void shell_exec_line(const char *line);

/* ============================================================================
 * Builtin Applet Handlers
 * ============================================================================ */

/* ============================================================================
 * Command table
 *
 * The table itself is defined near the bottom of this header.  It is declared
 * (tentatively) here so `help` and `which` can describe and resolve every
 * builtin from a single source of truth instead of a second hand-kept list.
 * ========================================================================== */

typedef struct
{
    const char *name;
    int (*func)(int argc, char **argv);
    const char *syn; /* one-line help ("[-n] <tx>  print text") */
    int show;        /* 1 = list in `help`; 0 = alias, hidden from the list */
} builtin_cmd_t;

static const builtin_cmd_t shell_builtins[]; /* tentative: filled in below */

static inline const builtin_cmd_t *sh_find_builtin(const char *name)
{
    for (int i = 0; shell_builtins[i].name; i++)
    {
        if (vfs_strcmp(shell_builtins[i].name, name) == 0)
            return &shell_builtins[i];
    }
    return NULL;
}

static inline int cmd_help(int argc, char **argv)
{
    if (argc > 1)
    {
        const builtin_cmd_t *e = sh_find_builtin(argv[1]);
        if (!e || !e->syn)
        {
            sh_puts("moonsh: no help for '");
            sh_puts(argv[1]);
            sh_puts("'\n");
            return 0;
        }
        sh_puts(argv[1]);
        sh_putc(' ');
        sh_puts(e->syn);
        sh_putc('\n');
        return 0;
    }

    sh_puts("moonsh builtins:\n");
    for (int i = 0; shell_builtins[i].name; i++)
    {
        const builtin_cmd_t *e = &shell_builtins[i];
        if (!e->show)
            continue;
        sh_puts("  ");
        sh_puts(e->name);
        int pad = 14 - (int)vfs_strlen(e->name);
        while (pad-- > 0)
            sh_putc(' ');
        sh_puts(e->syn);
        sh_putc('\n');
    }
    return 0;
}

static inline int cmd_echo(int argc, char **argv)
{
    int newline = 1;
    int escape = 0;
    int start = 1;

    while (start < argc && argv[start][0] == '-')
    {
        if (vfs_strcmp(argv[start], "-n") == 0)
        {
            newline = 0;
            start++;
        }
        else if (vfs_strcmp(argv[start], "-e") == 0)
        {
            escape = 1;
            start++;
        }
        else
        {
            break;
        }
    }

    for (int i = start; i < argc; i++)
    {
        const char *s = argv[i];
        while (*s)
        {
            if (escape && *s == '\\')
            {
                s++;
                if (*s == 'n')
                    sh_putc('\n');
                else if (*s == 't')
                    sh_putc('\t');
                else if (*s == 'r')
                    sh_putc('\r');
                else if (*s == 'e')
                    sh_putc('\x1b');
                else if (*s == '\\')
                    sh_putc('\\');
                else if (*s)
                    sh_putc(*s);
                if (*s)
                    s++;
            }
            else
            {
                sh_putc(*s++);
            }
        }
        if (i < argc - 1)
            sh_putc(' ');
    }
    if (newline)
        sh_putc('\n');
    return 0;
}

/* Parse a plain decimal or 0x-hex integer.  Deliberately not
 * shell_eval_expr(): printf/strings call sites would otherwise each inline a
 * copy of the expression parser and blow the 128 KiB user image window. */
static inline SH_NOINLINE int sh_parse_int(const char *s, long *out)
{
    int i = 0, neg = 0;
    unsigned long v = 0;
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (s[i] == '-' || s[i] == '+')
    {
        neg = (s[i] == '-');
        i++;
    }
    if (s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X'))
    {
        i += 2;
        if (!((s[i] >= '0' && s[i] <= '9') || ((s[i] | 0x20) >= 'a' && (s[i] | 0x20) <= 'f')))
            return -1;
        while ((s[i] >= '0' && s[i] <= '9') || ((s[i] | 0x20) >= 'a' && (s[i] | 0x20) <= 'f'))
        {
            int d = (s[i] <= '9') ? s[i] - '0' : ((s[i] | 0x20) - 'a' + 10);
            v = v * 16u + (unsigned long)d;
            i++;
        }
    }
    else
    {
        if (s[i] < '0' || s[i] > '9')
            return -1;
        while (s[i] >= '0' && s[i] <= '9')
        {
            v = v * 10u + (unsigned long)(s[i] - '0');
            i++;
        }
    }
    *out = neg ? -(long)v : (long)v;
    return 0;
}

/* Read one printf argument as an integer (0 when absent or malformed). */
static inline long sh_printf_arg_int(int argc, char **argv, int *argi)
{
    long v = 0;
    if (*argi < argc)
    {
        if (sh_parse_int(argv[*argi], &v) != 0)
            v = 0;
        (*argi)++;
    }
    return v;
}

/* printf <fmt> [args...]: %s %d %i %u %x %X %c %%, with '-'/'0' flags and
 * a numeric field width, plus \n \t \r \e \\ escapes.  The format is re-run
 * while arguments remain, matching POSIX printf. */
static inline int cmd_printf(int argc, char **argv)
{
    if (argc < 2)
        return 0;

    const char *fmt = argv[1];
    int argi = 2;

    do
    {
        const char *f = fmt;
        while (*f)
        {
            if (*f == '\\')
            {
                f++;
                switch (*f)
                {
                case 'n':
                    sh_putc('\n');
                    break;
                case 't':
                    sh_putc('\t');
                    break;
                case 'r':
                    sh_putc('\r');
                    break;
                case 'e':
                    sh_putc('\x1b');
                    break;
                case '\\':
                    sh_putc('\\');
                    break;
                case '\0':
                    sh_putc('\\');
                    f--;
                    break;
                default:
                    sh_putc('\\');
                    sh_putc(*f);
                    break;
                }
                if (*f)
                    f++;
                continue;
            }
            if (*f != '%')
            {
                sh_putc(*f++);
                continue;
            }
            f++; /* past '%' */
            if (*f == '%')
            {
                sh_putc('%');
                f++;
                continue;
            }

            int left = 0, zero = 0;
            while (*f == '-' || *f == '0')
            {
                if (*f == '-')
                    left = 1;
                else
                    zero = 1;
                f++;
            }
            int width = 0;
            while (*f >= '0' && *f <= '9')
            {
                width = width * 10 + (*f - '0');
                f++;
            }

            char num[24];
            int len = 0;
            char one[2] = {'\0', '\0'};
            switch (*f)
            {
            case 's':
            {
                const char *sval = (argi < argc) ? argv[argi++] : "";
                sh_emit_field(sval, (int)vfs_strlen(sval), width, left, 0);
                break;
            }
            case 'd':
            case 'i':
                len = sh_fmt_long(num, sh_printf_arg_int(argc, argv, &argi));
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'u':
                len = sh_fmt_ulong(num, (unsigned long)sh_printf_arg_int(argc, argv, &argi));
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'x':
                len = sh_fmt_hex(num, (unsigned long)sh_printf_arg_int(argc, argv, &argi), 0);
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'X':
                len = sh_fmt_hex(num, (unsigned long)sh_printf_arg_int(argc, argv, &argi), 1);
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'c':
            {
                int have = 0;
                if (argi < argc)
                {
                    one[0] = argv[argi][0];
                    have = (one[0] != '\0');
                    argi++;
                }
                sh_emit_field(one, have ? 1 : 0, width, left, 0);
                break;
            }
            case '\0':
                sh_putc('%');
                f--;
                break;
            default:
                sh_putc('%');
                sh_putc(*f);
                break;
            }
            if (*f)
                f++;
        }
    } while (argi < argc);

    return 0;
}

static inline int cmd_pwd(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    sh_puts(sh_cwd);
    sh_putc('\n');
    return 0;
}

static inline int cmd_cd(int argc, char **argv)
{
    const char *target = (argc > 1) ? argv[1] : "/";
    char resolved[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, target, resolved, sizeof(resolved));

    int idx = vfs_find(resolved);
    if (idx < 0 || !vfs_nodes[idx].is_dir)
    {
        sh_puts("cd: no such directory: ");
        sh_puts(target);
        sh_putc('\n');
        return 1;
    }
    vfs_strcpy(sh_cwd, resolved, sizeof(sh_cwd));
    return 0;
}

#include "applets/shell_file.h"
#include "applets/shell_pkg.h"
#include "applets/shell_linux.h"
#include "shell_disk.h"
#include "shell_net.h"
#include "shell_http.h"

static inline int cmd_grep(int argc, char **argv)
{
    int opt_i = 0, opt_n = 0, opt_v = 0;
    int start = 1;
    while (start < argc && argv[start][0] == '-')
    {
        for (int k = 1; argv[start][k]; k++)
        {
            if (argv[start][k] == 'i')
                opt_i = 1;
            else if (argv[start][k] == 'n')
                opt_n = 1;
            else if (argv[start][k] == 'v')
                opt_v = 1;
        }
        start++;
    }

    if (start >= argc)
    {
        sh_puts("usage: grep [-i] [-n] [-v] <pattern> [file...]\n");
        return 1;
    }

    const char *pat = argv[start++];
    int pat_len = vfs_strlen(pat);
    int matched_any = 0;

    const char *data = sh_stdin_data;
    char file_buf[VFS_FILE_MAX];
    if (start < argc)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[start], resolved, sizeof(resolved));
        int idx = vfs_find(resolved);
        if (idx < 0)
        {
            sh_puts("grep: '");
            sh_puts(argv[start]);
            sh_puts("': No such file\n");
            return 1;
        }
        int len = vfs_read_file(idx, file_buf, sizeof(file_buf));
        if (len < 0)
            return 1;
        data = file_buf;
    }

    if (!data)
        return 1;

    /* Scan line by line */
    const char *line_start = data;
    int line_no = 1;
    while (*line_start)
    {
        const char *line_end = line_start;
        while (*line_end && *line_end != '\n')
            line_end++;

        int line_len = (int)(line_end - line_start);
        int has_match = 0;

        for (int i = 0; i <= line_len - pat_len; i++)
        {
            int match = 1;
            for (int k = 0; k < pat_len; k++)
            {
                char c1 = line_start[i + k];
                char c2 = pat[k];
                if (opt_i)
                {
                    if (c1 >= 'A' && c1 <= 'Z')
                        c1 += 32;
                    if (c2 >= 'A' && c2 <= 'Z')
                        c2 += 32;
                }
                if (c1 != c2)
                {
                    match = 0;
                    break;
                }
            }
            if (match)
            {
                has_match = 1;
                break;
            }
        }

        if ((has_match && !opt_v) || (!has_match && opt_v))
        {
            matched_any = 1;
            if (opt_n)
            {
                sh_print_ulong((unsigned long)line_no);
                sh_putc(':');
            }
            for (int k = 0; k < line_len; k++)
                sh_putc(line_start[k]);
            sh_putc('\n');
        }

        line_start = *line_end == '\n' ? line_end + 1 : line_end;
        line_no++;
    }
    return matched_any ? 0 : 1;
}

static inline int cmd_hex(int argc, char **argv)
{
    if (argc < 2 && (!sh_stdin_data || sh_stdin_len == 0))
    {
        sh_puts("usage: hex <text>\n");
        return 1;
    }

    if (argc > 1)
    {
        /* Check if argv[1] is a file */
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[1], resolved, sizeof(resolved));
        int idx = vfs_find(resolved);
        if (idx >= 0 && !vfs_nodes[idx].is_dir)
        {
            char buf[VFS_FILE_MAX];
            int len = vfs_read_file(idx, buf, sizeof(buf));
            sh_hexdump(buf, len);
            return 0;
        }

        /* Concatenate text arguments */
        char text[SHELL_LINE_MAX];
        int pos = 0;
        for (int i = 1; i < argc; i++)
        {
            const char *s = argv[i];
            while (*s && pos < SHELL_LINE_MAX - 2)
                text[pos++] = *s++;
            if (i < argc - 1 && pos < SHELL_LINE_MAX - 2)
                text[pos++] = ' ';
        }
        text[pos] = '\0';
        sh_hexdump(text, pos);
    }
    else if (sh_stdin_data)
    {
        sh_hexdump(sh_stdin_data, sh_stdin_len);
    }
    return 0;
}

static inline int cmd_base64(int argc, char **argv)
{
    int decode = 0;
    int start = 1;
    if (start < argc && vfs_strcmp(argv[start], "-d") == 0)
    {
        decode = 1;
        start++;
    }

    const char *data = sh_stdin_data;
    char file_buf[VFS_FILE_MAX];
    if (start < argc)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[start], resolved, sizeof(resolved));
        int idx = vfs_find(resolved);
        if (idx >= 0 && !vfs_nodes[idx].is_dir)
        {
            int len = vfs_read_file(idx, file_buf, sizeof(file_buf));
            if (len >= 0)
                data = file_buf;
        }
        else
        {
            data = argv[start];
        }
    }

    if (!data)
        return 1;
    char out_buf[VFS_FILE_MAX];
    int dlen = vfs_strlen(data);
    if (decode)
    {
        sh_base64_decode(data, dlen, out_buf, sizeof(out_buf));
    }
    else
    {
        sh_base64_encode(data, dlen, out_buf, sizeof(out_buf));
    }
    sh_puts(out_buf);
    sh_putc('\n');
    return 0;
}

static inline int cmd_crc32(int argc, char **argv)
{
    const char *data = sh_stdin_data;
    char file_buf[VFS_FILE_MAX];
    if (argc > 1)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[1], resolved, sizeof(resolved));
        int idx = vfs_find(resolved);
        if (idx >= 0 && !vfs_nodes[idx].is_dir)
        {
            int len = vfs_read_file(idx, file_buf, sizeof(file_buf));
            if (len >= 0)
                data = file_buf;
        }
        else
        {
            data = argv[1];
        }
    }
    if (!data)
        data = "";
    uint32_t c = sh_crc32(data, vfs_strlen(data));
    sh_print_hex((unsigned long)c, 8);
    sh_puts("  ");
    sh_print_ulong((unsigned long)vfs_strlen(data));
    sh_putc('\n');
    return 0;
}

static inline int cmd_calc(int argc, char **argv)
{
    if (argc < 2)
    {
        sh_puts("usage: calc <expression...>\n");
        return 1;
    }
    char expr[SHELL_LINE_MAX];
    int pos = 0;
    for (int i = 1; i < argc; i++)
    {
        const char *s = argv[i];
        while (*s && pos < SHELL_LINE_MAX - 2)
            expr[pos++] = *s++;
        if (i < argc - 1 && pos < SHELL_LINE_MAX - 2)
            expr[pos++] = ' ';
    }
    expr[pos] = '\0';

    int64_t val = 0;
    if (shell_eval_expr(expr, &val) != 0)
    {
        sh_puts("calc: syntax error in expression\n");
        return 1;
    }
    sh_print_long((long)val);
    sh_putc('\n');
    return 0;
}

/* ============================================================================
 * Line / byte filters (sort, uniq, strings)
 *
 * These read a named file or the pipe/stdin buffer.  The line table is static
 * (it must outlive the sort loop); the /proc read buffer is a caller stack
 * frame so the 32-page image window does not pay for it.
 * ========================================================================== */
#define SH_FILTER_MAX_LINES 64
static const char *sh_filter_lines[SH_FILTER_MAX_LINES];
static int sh_filter_lens[SH_FILTER_MAX_LINES];

/* Resolve the filter input: a named file, else the pipe buffer.  Returns NULL
 * if a named file is missing/unreadable; *out_len gets the byte length.
 * `fbuf` is only used for synthesised /proc files; regular files are read in
 * place from their VFS node, keeping this off the 4 KiB shell stack and out
 * of .bss (the user image window is a hard 32 pages). */
static inline SH_NOINLINE const char *sh_filter_input(int argc, char **argv, int start, char *fbuf,
                                                      int fbuf_sz, int *out_len)
{
    *out_len = 0;
    if (start >= argc)
    {
        *out_len = sh_stdin_data ? sh_stdin_len : 0;
        return sh_stdin_data ? sh_stdin_data : "";
    }
    char resolved[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, argv[start], resolved, sizeof(resolved));
    int idx = vfs_find(resolved);
    if (idx < 0 || vfs_nodes[idx].is_dir)
        return NULL;
    int pidx = vfs_nodes[idx].parent_idx;
    if (pidx >= 0 && vfs_strcmp(vfs_nodes[pidx].name, "proc") == 0)
    {
        int len = vfs_read_file(idx, fbuf, fbuf_sz);
        if (len < 0)
            return NULL;
        *out_len = len;
        return fbuf;
    }
    *out_len = (int)vfs_nodes[idx].size;
    return vfs_nodes[idx].data;
}

/* Split `data` into lines (newline excluded) into the static table. */
static inline SH_NOINLINE int sh_filter_split(const char *data, int len)
{
    int n = 0, i = 0;
    while (i < len && n < SH_FILTER_MAX_LINES)
    {
        int s = i;
        while (i < len && data[i] != '\n')
            i++;
        sh_filter_lines[n] = data + s;
        sh_filter_lens[n] = i - s;
        n++;
        if (i < len)
            i++; /* skip '\n' */
    }
    return n;
}

static inline SH_NOINLINE int sh_line_eq(const char *a, int alen, const char *b, int blen)
{
    if (alen != blen)
        return 0;
    for (int i = 0; i < alen; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

/* Leading integer, for sort -n (0 when the line has no number). */
static inline SH_NOINLINE long sh_line_num(const char *s, int len)
{
    int i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    int neg = 0;
    if (i < len && (s[i] == '-' || s[i] == '+'))
    {
        neg = (s[i] == '-');
        i++;
    }
    long v = 0;
    while (i < len && s[i] >= '0' && s[i] <= '9')
    {
        v = v * 10 + (s[i] - '0');
        i++;
    }
    return neg ? -v : v;
}

static inline SH_NOINLINE int sh_cmp_line(const char *a, int alen, const char *b, int blen, int numeric)
{
    if (numeric)
    {
        long va = sh_line_num(a, alen);
        long vb = sh_line_num(b, blen);
        if (va < vb)
            return -1;
        if (va > vb)
            return 1;
        return 0;
    }
    int n = alen < blen ? alen : blen;
    for (int i = 0; i < n; i++)
    {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca != cb)
            return ca < cb ? -1 : 1;
    }
    if (alen == blen)
        return 0;
    return alen < blen ? -1 : 1;
}

static inline int cmd_sort(int argc, char **argv)
{
    int opt_r = 0, opt_n = 0, opt_u = 0;
    int start = 1;
    while (start < argc && argv[start][0] == '-' && argv[start][1])
    {
        if (vfs_strcmp(argv[start], "--") == 0)
        {
            start++;
            break;
        }
        for (int k = 1; argv[start][k]; k++)
        {
            if (argv[start][k] == 'r')
                opt_r = 1;
            else if (argv[start][k] == 'n')
                opt_n = 1;
            else if (argv[start][k] == 'u')
                opt_u = 1;
            else
            {
                sh_puts("sort: invalid option -- '");
                sh_putc(argv[start][k]);
                sh_puts("'\nusage: sort [-rnu] [file]\n");
                return 1;
            }
        }
        start++;
    }

    int len = 0;
    char pbuf[VFS_FILE_MAX];
    const char *data = sh_filter_input(argc, argv, start, pbuf, sizeof(pbuf), &len);
    if (!data)
    {
        sh_puts("sort: cannot read input\n");
        return 1;
    }

    int n = sh_filter_split(data, len);

    for (int i = 1; i < n; i++)
    {
        const char *kp = sh_filter_lines[i];
        int kl = sh_filter_lens[i];
        int j = i - 1;
        while (j >= 0)
        {
            int c = sh_cmp_line(sh_filter_lines[j], sh_filter_lens[j], kp, kl, opt_n);
            if (opt_r)
                c = -c;
            if (c <= 0)
                break;
            sh_filter_lines[j + 1] = sh_filter_lines[j];
            sh_filter_lens[j + 1] = sh_filter_lens[j];
            j--;
        }
        sh_filter_lines[j + 1] = kp;
        sh_filter_lens[j + 1] = kl;
    }

    for (int i = 0; i < n; i++)
    {
        if (opt_u && i > 0 &&
            sh_cmp_line(sh_filter_lines[i - 1], sh_filter_lens[i - 1], sh_filter_lines[i],
                        sh_filter_lens[i], opt_n) == 0)
            continue;
        for (int k = 0; k < sh_filter_lens[i]; k++)
            sh_putc(sh_filter_lines[i][k]);
        sh_putc('\n');
    }
    return 0;
}

static inline int cmd_uniq(int argc, char **argv)
{
    int opt_c = 0, opt_d = 0, opt_u = 0;
    int start = 1;
    while (start < argc && argv[start][0] == '-' && argv[start][1])
    {
        if (vfs_strcmp(argv[start], "--") == 0)
        {
            start++;
            break;
        }
        for (int k = 1; argv[start][k]; k++)
        {
            if (argv[start][k] == 'c')
                opt_c = 1;
            else if (argv[start][k] == 'd')
                opt_d = 1;
            else if (argv[start][k] == 'u')
                opt_u = 1;
            else
            {
                sh_puts("uniq: invalid option -- '");
                sh_putc(argv[start][k]);
                sh_puts("'\nusage: uniq [-cdu] [file]\n");
                return 1;
            }
        }
        start++;
    }

    int len = 0;
    char pbuf[VFS_FILE_MAX];
    const char *data = sh_filter_input(argc, argv, start, pbuf, sizeof(pbuf), &len);
    if (!data)
    {
        sh_puts("uniq: cannot read input\n");
        return 1;
    }

    int n = sh_filter_split(data, len);

    int i = 0;
    while (i < n)
    {
        int j = i + 1;
        while (j < n && sh_line_eq(sh_filter_lines[i], sh_filter_lens[i], sh_filter_lines[j],
                                   sh_filter_lens[j]))
            j++;
        int count = j - i;
        int dup = count > 1;
        int emit = (!opt_d && !opt_u) || (opt_d && dup) || (opt_u && !dup);
        if (emit)
        {
            if (opt_c)
            {
                char b[24];
                int l = sh_fmt_ulong(b, (unsigned long)count);
                for (int pad = 7 - l; pad > 0; pad--)
                    sh_putc(' ');
                sh_puts(b);
                sh_putc(' ');
            }
            for (int k = 0; k < sh_filter_lens[i]; k++)
                sh_putc(sh_filter_lines[i][k]);
            sh_putc('\n');
        }
        i = j;
    }
    return 0;
}

static inline int cmd_strings(int argc, char **argv)
{
    int minlen = 4;
    int start = 1;
    while (start < argc && argv[start][0] == '-')
    {
        if (vfs_strcmp(argv[start], "-n") == 0 && start + 1 < argc)
        {
            long v = 0;
            if (sh_parse_int(argv[start + 1], &v) == 0 && v > 0)
                minlen = (int)v;
            start += 2;
        }
        else if (argv[start][1] == 'n' && argv[start][2])
        {
            long v = 0;
            if (sh_parse_int(argv[start] + 2, &v) == 0 && v > 0)
                minlen = (int)v;
            start++;
        }
        else
        {
            break;
        }
    }

    int len = 0;
    char pbuf[VFS_FILE_MAX];
    const char *data = sh_filter_input(argc, argv, start, pbuf, sizeof(pbuf), &len);
    if (!data)
    {
        sh_puts("strings: cannot read input\n");
        return 1;
    }

    int i = 0;
    while (i < len)
    {
        int s = i;
        while (i < len)
        {
            unsigned char c = (unsigned char)data[i];
            if ((c >= 0x20 && c < 0x7f) || c == '\t')
                i++;
            else
                break;
        }
        if (i - s >= minlen)
        {
            for (int k = s; k < i; k++)
                sh_putc(data[k]);
            sh_putc('\n');
        }
        if (i == s)
            i++;
    }
    return 0;
}

static inline int cmd_seq(int argc, char **argv)
{
    int64_t start = 1, step = 1, last = 1;
    if (argc == 2)
    {
        shell_eval_expr(argv[1], &last);
    }
    else if (argc == 3)
    {
        shell_eval_expr(argv[1], &start);
        shell_eval_expr(argv[2], &last);
    }
    else if (argc >= 4)
    {
        shell_eval_expr(argv[1], &start);
        shell_eval_expr(argv[2], &step);
        shell_eval_expr(argv[3], &last);
    }
    else
    {
        sh_puts("usage: seq [start] [step] last\n");
        return 1;
    }

    if (step == 0)
        return 1;
    if (step > 0)
    {
        for (int64_t v = start; v <= last; v += step)
        {
            sh_print_long((long)v);
            sh_putc('\n');
        }
    }
    else
    {
        for (int64_t v = start; v >= last; v += step)
        {
            sh_print_long((long)v);
            sh_putc('\n');
        }
    }
    return 0;
}

static inline int cmd_yes(int argc, char **argv)
{
    const char *text = (argc > 1) ? argv[1] : "y";
    /* Bounded count in interactive environment to prevent infinite loop lockup */
    for (int i = 0; i < 50; i++)
    {
        sh_puts(text);
        sh_putc('\n');
    }
    return 0;
}

static inline int cmd_rand(int argc, char **argv)
{
    static uint32_t seed = 0x12345678;
    seed = seed * 1664525u + 1013904223u;
    int64_t min = 0, max = 65535;
    if (argc == 2)
    {
        shell_eval_expr(argv[1], &max);
    }
    else if (argc >= 3)
    {
        shell_eval_expr(argv[1], &min);
        shell_eval_expr(argv[2], &max);
    }
    if (max < min)
        max = min;
    uint32_t range = (uint32_t)(max - min + 1);
    uint32_t val = (uint32_t)min + (seed % (range ? range : 1));
    sh_print_ulong((unsigned long)val);
    sh_putc('\n');
    return 0;
}

/* 5x5 ASCII banner generator */
static inline int cmd_banner(int argc, char **argv)
{
    if (argc < 2)
    {
        sh_puts("usage: banner <text...>\n");
        return 1;
    }
    for (int row = 0; row < 5; row++)
    {
        for (int a = 1; a < argc; a++)
        {
            for (const char *p = argv[a]; *p; p++)
            {
                char c = *p;
                if (c >= 'a' && c <= 'z')
                    c -= 32;
                if (c == 'M')
                {
                    if (row == 0)
                        sh_puts("#   # ");
                    else if (row == 1)
                        sh_puts("## ## ");
                    else if (row == 2)
                        sh_puts("# # # ");
                    else if (row == 3)
                        sh_puts("#   # ");
                    else
                        sh_puts("#   # ");
                }
                else if (c == 'O')
                {
                    if (row == 0 || row == 4)
                        sh_puts(" ###  ");
                    else
                        sh_puts("#   # ");
                }
                else if (c == 'N')
                {
                    if (row == 0)
                        sh_puts("#   # ");
                    else if (row == 1)
                        sh_puts("##  # ");
                    else if (row == 2)
                        sh_puts("# # # ");
                    else if (row == 3)
                        sh_puts("#  ## ");
                    else
                        sh_puts("#   # ");
                }
                else if (c == 'S')
                {
                    if (row == 0 || row == 2 || row == 4)
                        sh_puts(" #### ");
                    else if (row == 1)
                        sh_puts("#     ");
                    else
                        sh_puts("    # ");
                }
                else if (c == 'H')
                {
                    if (row == 2)
                        sh_puts("##### ");
                    else
                        sh_puts("#   # ");
                }
                else
                {
                    /* Generic block */
                    if (row == 0 || row == 4)
                        sh_puts("##### ");
                    else
                        sh_puts("#   # ");
                }
            }
            sh_puts("  ");
        }
        sh_putc('\n');
    }
    return 0;
}

static inline int cmd_true(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return 0;
}

static inline int cmd_false(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return 1;
}

static inline int cmd_test(int argc, char **argv)
{
    /* test / [ */
    if (argc > 1 && vfs_strcmp(argv[argc - 1], "]") == 0)
    {
        argc--; /* remove trailing ] */
    }
    if (argc <= 1)
        return 1;

    if (argc == 2)
    {
        return argv[1][0] == '\0' ? 1 : 0;
    }

    if (argc == 3)
    {
        if (vfs_strcmp(argv[1], "-z") == 0)
            return argv[2][0] == '\0' ? 0 : 1;
        if (vfs_strcmp(argv[1], "-n") == 0)
            return argv[2][0] != '\0' ? 0 : 1;
        if (vfs_strcmp(argv[1], "-e") == 0)
        {
            char res[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[2], res, sizeof(res));
            return vfs_find(res) >= 0 ? 0 : 1;
        }
        if (vfs_strcmp(argv[1], "-f") == 0)
        {
            char res[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[2], res, sizeof(res));
            int idx = vfs_find(res);
            return (idx >= 0 && !vfs_nodes[idx].is_dir) ? 0 : 1;
        }
        if (vfs_strcmp(argv[1], "-d") == 0)
        {
            char res[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[2], res, sizeof(res));
            int idx = vfs_find(res);
            return (idx >= 0 && vfs_nodes[idx].is_dir) ? 0 : 1;
        }
    }

    if (argc == 4)
    {
        if (vfs_strcmp(argv[2], "=") == 0 || vfs_strcmp(argv[2], "==") == 0)
        {
            return vfs_strcmp(argv[1], argv[3]) == 0 ? 0 : 1;
        }
        if (vfs_strcmp(argv[2], "!=") == 0)
        {
            return vfs_strcmp(argv[1], argv[3]) != 0 ? 0 : 1;
        }
        int64_t v1 = 0, v2 = 0;
        shell_eval_expr(argv[1], &v1);
        shell_eval_expr(argv[3], &v2);
        if (vfs_strcmp(argv[2], "-eq") == 0)
            return v1 == v2 ? 0 : 1;
        if (vfs_strcmp(argv[2], "-ne") == 0)
            return v1 != v2 ? 0 : 1;
        if (vfs_strcmp(argv[2], "-lt") == 0)
            return v1 < v2 ? 0 : 1;
        if (vfs_strcmp(argv[2], "-le") == 0)
            return v1 <= v2 ? 0 : 1;
        if (vfs_strcmp(argv[2], "-gt") == 0)
            return v1 > v2 ? 0 : 1;
        if (vfs_strcmp(argv[2], "-ge") == 0)
            return v1 >= v2 ? 0 : 1;
    }
    return 1;
}

static inline int cmd_export(int argc, char **argv)
{
    if (argc == 1)
    {
        for (int i = 0; i < SHELL_ENV_MAX; i++)
        {
            if (sh_envs[i].in_use)
            {
                sh_puts(sh_envs[i].name);
                sh_putc('=');
                sh_puts(sh_envs[i].val);
                sh_putc('\n');
            }
        }
        return 0;
    }
    for (int i = 1; i < argc; i++)
    {
        char *eq = argv[i];
        while (*eq && *eq != '=')
            eq++;
        if (*eq == '=')
        {
            *eq = '\0';
            sh_setenv(argv[i], eq + 1);
        }
    }
    return 0;
}

static inline int cmd_unset(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        sh_unsetenv(argv[i]);
    return 0;
}

static inline int cmd_alias(int argc, char **argv)
{
    if (argc == 1)
    {
        for (int i = 0; i < SHELL_ALIAS_MAX; i++)
        {
            if (sh_aliases[i].in_use)
            {
                sh_puts("alias ");
                sh_puts(sh_aliases[i].name);
                sh_puts("='");
                sh_puts(sh_aliases[i].val);
                sh_puts("'\n");
            }
        }
        return 0;
    }
    for (int i = 1; i < argc; i++)
    {
        char *eq = argv[i];
        while (*eq && *eq != '=')
            eq++;
        if (*eq == '=')
        {
            *eq = '\0';
            sh_set_alias(argv[i], eq + 1);
        }
        else
        {
            const char *val = sh_get_alias(argv[i]);
            if (val)
            {
                sh_puts(argv[i]);
                sh_puts("='");
                sh_puts(val);
                sh_puts("'\n");
            }
        }
    }
    return 0;
}

static inline int cmd_unalias(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
    {
        for (int k = 0; k < SHELL_ALIAS_MAX; k++)
        {
            if (sh_aliases[k].in_use && vfs_strcmp(sh_aliases[k].name, argv[i]) == 0)
            {
                sh_aliases[k].in_use = 0;
            }
        }
    }
    return 0;
}

static inline int cmd_which(int argc, char **argv)
{
    if (argc < 2)
        return 1;
    int rc = 0;
    for (int i = 1; i < argc; i++)
    {
        const char *a = sh_get_alias(argv[i]);
        if (a)
        {
            sh_puts(argv[i]);
            sh_puts(": aliased to ");
            sh_puts(a);
            sh_putc('\n');
            continue;
        }
        if (sh_find_builtin(argv[i]))
        {
            /* Every builtin is also a file in /bin (see shell_binfs.h), so
             * `which` reports the path like Linux does, not a private
             * "shell builtin" tag. */
            char bin_path[VFS_PATH_MAX];
            vfs_bin_resolve(argv[i], bin_path, sizeof(bin_path));
            sh_puts(bin_path);
            sh_putc('\n');
            continue;
        }
        sh_puts(argv[i]);
        sh_puts(": not found\n");
        rc = 1;
    }
    return rc;
}

static inline int cmd_source(int argc, char **argv)
{
    if (argc < 2)
    {
        sh_puts("usage: source <file>\n");
        return 1;
    }
    char resolved[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, argv[1], resolved, sizeof(resolved));
    int idx = vfs_find(resolved);
    if (idx < 0 || vfs_nodes[idx].is_dir)
    {
        sh_puts("source: cannot open '");
        sh_puts(argv[1]);
        sh_puts("'\n");
        return 1;
    }
    char buf[VFS_FILE_MAX];
    int len = vfs_read_file(idx, buf, sizeof(buf));
    if (len < 0)
        return 1;

    char *line = buf;
    while (*line)
    {
        char *end = line;
        while (*end && *end != '\n')
            end++;
        if (*end)
            *end++ = '\0';
        shell_exec_line(line);
        if (sh_exit_requested)
        {
            sh_exit_requested = 0; /* exit leaves the script, not the shell */
            break;
        }
        line = end;
    }
    return 0;
}

static inline int cmd_history(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    int entries = sh_hist_count < SHELL_HIST_MAX ? sh_hist_count : SHELL_HIST_MAX;
    for (int i = 0; i < entries; i++)
    {
        sh_print_ulong((unsigned long)(i + 1));
        sh_puts("  ");
        sh_puts(sh_hist[i]);
        sh_putc('\n');
    }
    return 0;
}

static inline int cmd_clear(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_console_clear)
        moonsh_console_clear();
    else
        sh_puts("\x1b[2J\x1b[H");
    return 0;
}

static inline int cmd_console(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_console_mode)
    {
        sh_puts(moonsh_console_mode()
                    ? "console: split - shell on VGA + virtio-kbd (serial keeps boot log)\n"
                    : "console: mirror - shell on serial + VGA\n");
    }
    else
    {
        sh_puts("console: kernel status unavailable in this build\n");
    }
    return 0;
}

static inline int cmd_yield(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    moonlight_yield();
    sh_puts("yielded OK\n");
    return 0;
}

static inline int cmd_sleep(int argc, char **argv)
{
    if (argc < 2)
    {
        sh_puts("usage: sleep <ticks>\n");
        return 1;
    }
    int64_t n = 0;
    if (shell_eval_expr(argv[1], &n) != 0 || n < 0)
    {
        sh_puts("usage: sleep <ticks>\n");
        return 1;
    }
    uint64_t start = vfs_get_time();
    while (vfs_get_time() - start < (uint64_t)n)
    {
        moonlight_yield();
    }
    sh_puts("slept ");
    sh_print_ulong((unsigned long)n);
    sh_puts(" ticks\n");
    return 0;
}

static inline int cmd_uptime(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    uint64_t t = vfs_get_time();
    sh_puts("ticks: ");
    sh_print_ulong((unsigned long)t);
    uint32_t secs = (uint32_t)(t / 10000000ULL);
    uint32_t mins = secs / 60;
    uint32_t hrs = mins / 60;
    sh_puts(" (up ");
    if (hrs > 0)
    {
        sh_print_ulong((unsigned long)hrs);
        sh_puts("h ");
    }
    sh_print_ulong((unsigned long)(mins % 60));
    sh_puts("m ");
    sh_print_ulong((unsigned long)(secs % 60));
    sh_puts("s)\n");
    return 0;
}

static inline int cmd_uname(int argc, char **argv)
{
    int opt_a = 0;
    for (int i = 1; i < argc; i++)
    {
        if (vfs_strcmp(argv[i], "-a") == 0)
            opt_a = 1;
    }
    if (opt_a)
    {
        sh_puts("MoonlightOS moonlight 0.3.0 rv64 Sv39 riscv64 GNU/Moonlight\n");
    }
    else
    {
        sh_puts("MoonlightOS 0.3 (rv64 Sv39 microkernel)\n");
    }
    return 0;
}

static inline int cmd_kbd(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    char kb[160];
    for (int i = 0; i < 160; i++)
        kb[i] = '\0';
    if (moonsh_kbd_status)
    {
        int n = moonsh_kbd_status(kb, sizeof(kb));
        if (n > 0)
        {
            sh_puts("kbd: ");
            sh_puts(kb);
            sh_putc('\n');
        }
        else
        {
            sh_puts("kbd: driver present, status unavailable\n");
        }
    }
    else
    {
        sh_puts("kbd: merged virtio-input + UART ring (kernel status needs INFO path)\n");
    }
    sh_puts("shell input: lines=");
    sh_print_ulong(sh_stat_lines);
    sh_puts(" chars=");
    sh_print_ulong(sh_stat_chars);
    sh_putc('\n');
    return 0;
}

static inline int cmd_ps(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_ps_line)
    {
        char pb[256];
        unsigned cur = 0;
        int any = 0;
        sh_puts("TID NAME         STATE     QUBE  CAPS FRAMES  PC\n");
        while (moonsh_ps_line(pb, sizeof(pb), &cur))
        {
            sh_puts(pb);
            any = 1;
        }
        if (!any)
            sh_puts("ps: kernel introspection unavailable (SYSINFO refused)\n");
        sh_puts("shell: hart0 M-mode idle (outside TCB table)\n");
    }
    else
    {
        /* No fabricated table: an invented process list is worse than an
         * honest gap (production-readiness S4/R4.2). The shipped shell
         * installs the SYSINFO hook; only host-sim shells land here. */
        sh_puts("ps: kernel introspection unavailable in this build\n");
    }
    return 0;
}

static inline int cmd_kill(int argc, char **argv)
{
    int op = 0;
    int start = 1;
    if (start < argc && argv[start][0] == '-')
    {
        if (vfs_strcmp(argv[start], "-STOP") == 0)
            op = 1;
        else if (vfs_strcmp(argv[start], "-CONT") == 0)
            op = 2;
        start++;
    }
    if (start >= argc)
    {
        sh_puts("usage: kill [-STOP|-CONT] <tid>\n");
        return 1;
    }
    int64_t tid = 0;
    if (shell_eval_expr(argv[start], &tid) != 0 || tid <= 0)
    {
        sh_puts("usage: kill [-STOP|-CONT] <tid>\n");
        return 1;
    }

    if (!moonsh_kill_tid)
    {
        sh_puts("kill: unsupported by the V2 UABI (no process-control syscall)\n");
        return 1;
    }
    int r = moonsh_kill_tid((long)tid, op);
    if (r == 0)
    {
        sh_puts(op == 0 ? "killed tid " : op == 1 ? "stopped tid " : "resumed tid ");
        sh_print_ulong((unsigned long)tid);
        sh_putc('\n');
    }
    else
    {
        sh_puts("kill: no such thread: ");
        sh_print_ulong((unsigned long)tid);
        sh_putc('\n');
    }
    return 0;
}

static inline int cmd_nice(int argc, char **argv)
{
    if (argc < 3)
    {
        sh_puts("usage: nice <tid> <prio 0-255>\n");
        return 1;
    }
    int64_t tid = 0, prio = 0;
    if (shell_eval_expr(argv[1], &tid) != 0 || shell_eval_expr(argv[2], &prio) != 0 || prio < 0 ||
        prio > 255)
    {
        sh_puts("usage: nice <tid> <prio 0-255>\n");
        return 1;
    }

    if (!moonsh_nice_tid)
    {
        sh_puts("nice: unsupported by the V2 UABI (no priority syscall)\n");
        return 1;
    }
    int r = moonsh_nice_tid((long)tid, (int)prio);
    if (r == 0)
    {
        sh_puts("tid ");
        sh_print_ulong((unsigned long)tid);
        sh_puts(" now prio ");
        sh_print_ulong((unsigned long)prio);
        sh_putc('\n');
    }
    return 0;
}

/* Print what a weak status hook filled in, or an honest gap. Never invent
 * numbers (production-readiness S4/R4.2); host-sim shells have no hook. */
static inline int sh_status_hook(int (*hook)(char *, unsigned), char *buf, unsigned cap,
                                 const char *fallback)
{
    if (hook && hook(buf, cap) > 0)
        sh_puts(buf);
    else
        sh_puts(fallback);
    return 0;
}

static inline int cmd_mem(int argc, char **argv)
{
    char mb[256];
    (void)argc;
    (void)argv;
    return sh_status_hook(moonsh_mem_status, mb, sizeof(mb),
                          "mem: kernel introspection unavailable in this build\n");
}

static inline int cmd_ipc(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    sh_puts("Microkernel IPC Registry:\n");
    sh_puts("  EP 1  : moonsh (Shell Application)\n");
    sh_puts("  EP 2  : mem_server (VSpace Frame Management)\n");
    sh_puts("  EP 3  : console (Text Rendering Engine)\n");
    sh_puts("  EP 4  : tty (Line Discipline & Buffer Management)\n");
    sh_puts("  EP 8  : vault (Key/Secret Service)\n");
    sh_puts("  EP 9  : cryptblk (Encrypted Block Device)\n");
    sh_puts("  EP 10 : gui (VirtIO Display & Input Driver)\n");
    char ib[192];
    return sh_status_hook(moonsh_ipc_status, ib, sizeof(ib),
                          "ipc: live queue depths unavailable in this build\n");
}

static inline int cmd_dmesg(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    char pbuf[VFS_FILE_MAX];
    vfs_read_proc("version", pbuf, sizeof(pbuf));
    sh_puts(pbuf);
    /* Drain the kernel log ring (console.c, V2_INV_KLOG) via the platform
     * hook; host-sim shells have no hook and keep the honest fallback. */
    {
        static char buf[4096] __attribute__((aligned(8))); /* KLOG range check needs 8B alignment */
        int n = moonsh_dmesg ? moonsh_dmesg(buf, sizeof(buf)) : -1;
        if (n > 0)
        {
            int i;
            for (i = 0; i < n; i++) /* bound: hook returns <= sizeof(buf) */
                sh_putc(buf[i]);
            if (n == 0 || buf[n - 1] != '\n')
                sh_putc('\n');
        }
        else
        {
            sh_puts("dmesg: kernel log ring unavailable in this build\n");
            sh_puts("dmesg: boot messages were written to the serial console\n");
        }
    }
    return 0;
}

/* respawn <tid>: reclaim + respawn a supervised stateless service
 * (mem/console/tty/net/gui) via V2_INV_RESPAWN. Exercises the same
 * budget path as the kernel fault hook; vault/cryptblk refuse. */
static inline int cmd_respawn(int argc, char **argv)
{
    long tid = -1;
    long rc;
    if (argc < 2 || sh_parse_int(argv[1], &tid) != 0 || tid < 0)
    {
        sh_puts("usage: respawn <tid>\n");
        return 1;
    }
    if (!moonsh_invoke)
    {
        sh_puts("respawn: no kernel invoke hook\n");
        return 1;
    }
    rc = moonsh_invoke(SH_INV_RESPAWN, tid, 0, 0);
    if (rc == 0)
        sh_puts("respawn: ok (see serial [supervise] line)\n");
    else
        sh_puts("respawn: refused (not supervised or budget exhausted)\n");
    return rc == 0 ? 0 : 1;
}

static inline int cmd_poweroff(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_system_reset)
    {
        sh_puts("powering off...\n");
        moonsh_system_reset(0);
        sh_puts("moonsh: kernel refused the reset request\n");
    }
    else
    {
        sh_puts("poweroff: no kernel power hook\n");
    }
    return 0;
}

static inline int cmd_reboot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_system_reset)
    {
        sh_puts("rebooting...\n");
        moonsh_system_reset(1);
        sh_puts("moonsh: kernel refused the reset request\n");
    }
    else
    {
        sh_puts("reboot: no kernel power hook\n");
    }
    return 0;
}

static inline int cmd_exit(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    sh_puts("Goodbye!\n");
    sh_exit_requested = 1;
    return 0;
}

/* ============================================================================
 * Command Dispatch Table
 *
 * Single source of truth for dispatch, `help`, and `which`.  `syn` is the
 * one-line help printed by `help <cmd>`; rows with show == 0 are aliases of
 * the preceding primary and are kept out of the `help` listing.
 * ============================================================================ */

#define SH_HELP_HELP "[cmd]  list builtins, or describe one (busybox too)"
#define SH_HELP_ECHO "[-n] [-e] <text>  print text (+ newline unless -n)"
#define SH_HELP_HEX "<text>|file  hexdump bytes"
#define SH_HELP_CRC "<file>|text  compute IEEE CRC-32"
#define SH_HELP_CALC "<expr>  integer arithmetic (+ - * / % & | ^ << >>)"
#define SH_HELP_TEST "<cond>  test (-z -n = != -eq -f -d)"
#define SH_HELP_EXPORT "[name=value]  show or set environment variables"
#define SH_HELP_SOURCE "<file>  execute a shell script"
#define SH_HELP_PKG "<cmd> [name]  package manager (list/avail/info/install/remove/files)"
#define SH_HELP_LINUX "run the Linux ABI demo (spawns a thread tagged for Linux syscalls)"
#define SH_HELP_WHICH "<cmd>  identify a command (builtin / alias / not found)"
#define SH_HELP_CLEAR "clear the screen (cls too)"
#define SH_HELP_UPTIME "time since boot (ticks too)"
#define SH_HELP_VER "OS version (uname too)"
#define SH_HELP_MEM "allocator + page-table usage (free too)"
#define SH_HELP_EXIT "[code]  leave the shell"

/* Defined after the table it dispatches into (see cmd_busybox below). */
static inline int cmd_busybox(int argc, char **argv);

static const builtin_cmd_t shell_builtins[] = {
    {"help", cmd_help, SH_HELP_HELP, 1},
    {"?", cmd_help, SH_HELP_HELP, 0},
    {"busybox", cmd_busybox, "[applet [args]]  run a /bin applet, or list them all", 0},
    {"echo", cmd_echo, SH_HELP_ECHO, 1},
    {"printf", cmd_printf, "<fmt> [args...]  formatted print (%s %d %u %x %c %%)", 1},
    {"pwd", cmd_pwd, "print working directory", 1},
    {"cd", cmd_cd, "[dir]  change directory (no arg: /)", 1},
    {"ls", cmd_ls, "[-lart] [-A] [-h] [-R] [-d] [-1] [-F] [-p] [-S] [dir]  list files", 1},
    {"cat", cmd_cat, "[-n] <file>...  print file contents", 1},
    {"touch", cmd_touch, "<file>...  create or update file", 1},
    {"write", cmd_write, "[-a] [-x] <file> <text...>  write a file (append / hex bytes)", 1},
    {"rm", cmd_rm, "[-f] [-r] <file>  delete own closed file", 1},
    {"cp", cmd_cp, "<src> <dst>  copy file", 1},
    {"mv", cmd_mv, "<src> <dst>  move / rename file", 1},
    {"mkdir", cmd_mkdir, "[-p] <dir>  create directory", 1},
    {"rmdir", cmd_rmdir, "<dir>  remove empty directory", 1},
    {"head", cmd_head, "[-n N]  print first N lines", 1},
    {"tail", cmd_tail, "[-n N]  print last N lines", 1},
    {"wc", cmd_wc, "[-l -w -c]  word, line, char count", 1},
    {"grep", cmd_grep, "[-i -n -v] <pattern> [file]  search text", 1},
    {"stat", cmd_stat, "<file>  file status and metadata", 1},
    {"sync", cmd_sync, "commit the filesystem to the sealed disk", 1},
    {"mount", cmd_mount, "restore the filesystem from the sealed disk", 1},
    {"net", cmd_net, "show the network address (ip/gw/dns)", 1},
    {"ping", cmd_ping, "<a.b.c.d>  one ICMP echo via the net service", 1},
    {"wget", cmd_wget, "[-o <file>] <a.b.c.d> [port] [path]  HTTP GET; -o stores the body in the VFS", 1},
    {"find", cmd_find, "[path]  find files", 1},
    {"tee", cmd_tee, "[-a] <file>  replicate input to stdout & file", 1},
    {"hex", cmd_hex, SH_HELP_HEX, 1},
    {"hd", cmd_hex, SH_HELP_HEX, 0},
    {"hexdump", cmd_hex, SH_HELP_HEX, 0},
    {"xxd", cmd_hex, SH_HELP_HEX, 0},
    {"base64", cmd_base64, "[-d] [string|file]  encode or decode Base64", 1},
    {"crc32", cmd_crc32, SH_HELP_CRC, 1},
    {"sum", cmd_crc32, SH_HELP_CRC, 0},
    {"calc", cmd_calc, SH_HELP_CALC, 1},
    {"expr", cmd_calc, SH_HELP_CALC, 0},
    {"sort", cmd_sort, "[-r] [-n] [-u] [file]  sort lines", 1},
    {"uniq", cmd_uniq, "[-c] [-d] [-u] [file]  filter adjacent duplicate lines", 1},
    {"strings", cmd_strings, "[-n N] [file]  print printable strings (default 4)", 1},
    {"seq", cmd_seq, "[first] [incr] last  print a sequence of numbers", 1},
    {"yes", cmd_yes, "[str]  output a string repeatedly", 1},
    {"rand", cmd_rand, "[min max]  pseudo-random number", 1},
    {"banner", cmd_banner, "<text>  render a 5x5 ASCII banner", 1},
    {"test", cmd_test, SH_HELP_TEST, 1},
    {"[", cmd_test, SH_HELP_TEST, 0},
    {"true", cmd_true, "return 0", 1},
    {"false", cmd_false, "return 1", 1},
    {"export", cmd_export, SH_HELP_EXPORT, 1},
    {"env", cmd_export, SH_HELP_EXPORT, 0},
    {"set", cmd_export, SH_HELP_EXPORT, 0},
    {"unset", cmd_unset, "<var>  unset environment variable", 1},
    {"pkg", cmd_pkg, SH_HELP_PKG, 1},
    {"linux", cmd_linux, SH_HELP_LINUX, 1},
    {"source", cmd_source, SH_HELP_SOURCE, 1},
    {".", cmd_source, SH_HELP_SOURCE, 0},
    {"alias", cmd_alias, "[name=value]  define or list aliases", 1},
    {"unalias", cmd_unalias, "<name>  remove an alias", 1},
    {"which", cmd_which, SH_HELP_WHICH, 1},
    {"type", cmd_which, SH_HELP_WHICH, 0},
    {"history", cmd_history, "list recent commands (!! / !n repeat)", 1},
    {"clear", cmd_clear, SH_HELP_CLEAR, 1},
    {"cls", cmd_clear, SH_HELP_CLEAR, 0},
    {"console", cmd_console, "show serial/VGA routing (split vs mirror)", 1},
    {"yield", cmd_yield, "yield the CPU (ecall test)", 1},
    {"sleep", cmd_sleep, "<ticks>  wait N 100ms timer ticks", 1},
    {"uptime", cmd_uptime, SH_HELP_UPTIME, 1},
    {"ticks", cmd_uptime, SH_HELP_UPTIME, 0},
    {"date", cmd_uptime, SH_HELP_UPTIME, 0},
    {"time", cmd_uptime, SH_HELP_UPTIME, 0},
    {"ver", cmd_uname, SH_HELP_VER, 1},
    {"version", cmd_uname, SH_HELP_VER, 0},
    {"uname", cmd_uname, "[-a -s -r -m]  system information", 0},
    {"kbd", cmd_kbd, "keyboard driver status", 1},
    {"ps", cmd_ps, "threads + next pick (cooperative dispatch)", 1},
    {"kill", cmd_kill, "[-STOP|-CONT] <tid>  destroy | suspend | resume", 1},
    {"nice", cmd_nice, "<tid> <prio>  retarget priority 0-255 (0 highest)", 1},
    {"mem", cmd_mem, SH_HELP_MEM, 1},
    {"free", cmd_mem, SH_HELP_MEM, 0},
    {"ipc", cmd_ipc, "IPC subsystem table and status", 1},
    {"dmesg", cmd_dmesg, "display kernel boot messages", 1},
    {"respawn", cmd_respawn, "<tid>  restart a supervised service", 1},
    {"poweroff", cmd_poweroff, "halt the machine (SBI SRST)", 1},
    {"reboot", cmd_reboot, "reset the machine (SBI SRST)", 1},
    {"exit", cmd_exit, SH_HELP_EXIT, 1},
    {"quit", cmd_exit, SH_HELP_EXIT, 0},
    {NULL, NULL, NULL, 0}};

/* Populate /bin from the builtin table: one file per utility, all hard
 * links to the multi-call image (shell_binfs.h). Deriving the catalog from
 * shell_builtins[] is the point - there is no second list to keep in step,
 * so a new builtin becomes a new /bin file on the next call and `ls /bin`
 * can never disagree with `help`. Idempotent and cheap after the first call
 * (vfs_bin_register de-duplicates by name). Names that are not filenames are
 * skipped: the POSIX `.` shorthand has no /bin file on Linux either, so
 * `vfs_bin_register` refuses it and `which .` reports the builtin path only
 * as a courtesy. */
static int shell_bin_synced;

static inline void shell_bin_sync(void)
{
    if (shell_bin_synced)
        return;
    for (int i = 0; shell_builtins[i].name != NULL; i++)
        vfs_bin_register(shell_builtins[i].name);
    shell_bin_synced = 1;
}

/* busybox [applet [args...]] - the multi-call entry point, as on Linux.
 * No argument lists /bin (the same names, one per column); with an applet
 * it runs that applet with argv shifted so the applet still sees its own
 * name at argv[0] and its arguments after it. */
static inline int cmd_busybox(int argc, char **argv)
{
    shell_bin_sync();
    if (argc < 2)
    {
        sh_puts("BusyBox multi-call applets in /bin (");
        sh_print_ulong((unsigned long)vfs_bin_count());
        sh_puts(" files, one inode):\n");
        int col = 0;
        for (int i = 0; i < vfs_bin_count(); i++)
        {
            const char *n = vfs_bin_name(i);
            if (!n)
                continue;
            sh_puts(n);
            for (int k = vfs_strlen(n); k < 16; k++)
                sh_putc(' ');
            if (++col % 4 == 0)
                sh_putc('\n');
        }
        if (col % 4 != 0)
            sh_putc('\n');
        sh_puts("usage: busybox <applet> [args...]    or    /bin/<applet> [args...]\n");
        return 0;
    }
    const builtin_cmd_t *b = sh_find_builtin(argv[1]);
    if (!b)
    {
        sh_puts("busybox: applet not found: ");
        sh_puts(argv[1]);
        sh_putc('\n');
        return 127;
    }
    return b->func(argc - 1, argv + 1);
}

/* Single command execution */
static inline int shell_exec_single_cmd(char *cmd_line)
{
    /* Skip leading whitespace */
    while (*cmd_line == ' ' || *cmd_line == '\t')
        cmd_line++;
    if (*cmd_line == '\0' || *cmd_line == '#')
        return 0;

    /* Check for output redirection (> or >>) */
    char *redir_target = NULL;
    int append = 0;
    char *p = cmd_line;

    while (*p)
    {
        if (*p == '>')
        {
            *p = '\0';
            p++;
            if (*p == '>')
            {
                append = 1;
                p++;
            }
            while (*p == ' ' || *p == '\t')
                p++;
            redir_target = p;
            /* strip trailing whitespace from target */
            char *te = redir_target;
            while (*te && *te != ' ' && *te != '\t')
                te++;
            *te = '\0';
            break;
        }
        p++;
    }

    /* Tokenize command */
    char *argv[SHELL_ARGS_MAX];
    int argc = sh_tokenize(cmd_line, argv, SHELL_ARGS_MAX);
    if (argc == 0)
        return 0;

    /* Check for alias replacement on first argument */
    const char *aliased = sh_get_alias(argv[0]);
    if (aliased)
    {
        char expanded[SHELL_LINE_MAX];
        vfs_strcpy(expanded, aliased, sizeof(expanded));
        for (int i = 1; i < argc; i++)
        {
            vfs_strcat(expanded, " ", sizeof(expanded));
            vfs_strcat(expanded, argv[i], sizeof(expanded));
        }
        return shell_exec_single_cmd(expanded);
    }

    /* Setup redirection if requested. Save/restore only when active:
     * an unconditional restore would clobber pipe-capture buf_pos
     * (stage-1 writes share sh_out_active, entry copy has buf_pos=0). */
    shell_out_t old_out;
    int did_redir = 0;
    int redir_fd = -1;
    if (redir_target && *redir_target)
    {
        old_out = sh_out_active;
        did_redir = 1;
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, redir_target, resolved, sizeof(resolved));
        redir_fd = vfs_find(resolved);
        if (redir_fd < 0)
        {
            redir_fd = vfs_create_node(resolved, 0);
        }
        if (redir_fd >= 0)
        {
            if (!append)
                vfs_nodes[redir_fd].size = 0;
            sh_out_active.mode = OUT_VFS_FILE;
            sh_out_active.vfs_fd = redir_fd;
            sh_out_active.append = append;
        }
    }

    /* Linux-style resolution: a utility is a file, so `/bin/ls`, `./ls` and
     * `ls` name the same applet. Canonicalize the operand and, when it
     * spells a /bin child, look the applet up by its file name. argv is
     * left untouched, so the applet still sees how it was invoked.
     *
     * cmd_path lives at function scope on purpose: vfs_bin_path() returns a
     * pointer INTO its argument (the name after "/bin/"), not a copy, so
     * cmd_name aliases this buffer for the rest of the function. Holding it
     * in a nested block left cmd_name dangling at the builtin loop below - an
     * ASan stack-use-after-scope, and in a real frame a name overwritten by
     * whatever reused the stack slot. */
    char cmd_path[VFS_PATH_MAX];
    const char *cmd_name = argv[0];
    {
        vfs_resolve_path(sh_cwd, argv[0], cmd_path, sizeof(cmd_path));
        const char *applet = vfs_bin_path(cmd_path);
        if (applet)
            cmd_name = applet;
    }

    int status = 127;
    for (int i = 0; shell_builtins[i].name != NULL; i++)
    {
        if (vfs_strcmp(shell_builtins[i].name, cmd_name) == 0)
        {
            status = shell_builtins[i].func(argc, argv);
            break;
        }
    }

    /* Not a builtin: an installed package command (/pkg/bin/<name>, a script
     * placed by `pkg install`) runs next. */
    if (status == 127)
    {
        int rc = pkg_run(cmd_name);
        if (rc >= 0)
            status = rc;
    }

    if (status == 127)
    {
        sh_puts("moonsh: unknown command: ");
        sh_puts(argv[0]);
        sh_puts("\nType 'help' for available commands\n");
    }

    /* Restore output (only if redirected) */
    if (did_redir)
        sh_out_active = old_out;
    sh_last_status = status;
    return status;
}

/* Pipeline and semicolon command line executor */
void shell_exec_line(const char *line)
{
    if (!vfs_initialized)
        vfs_init();
    shell_bin_sync(); /* /bin exists before the first command runs */
    while (*line == ' ' || *line == '\t')
        line++;
    if (*line == '\0' || *line == '#')
        return;

    /* History expansion */
    if (line[0] == '!')
    {
        const char *exp = NULL;
        if (line[1] == '!')
        {
            int entries = sh_hist_count < SHELL_HIST_MAX ? sh_hist_count : SHELL_HIST_MAX;
            if (entries == 0)
            {
                sh_puts("moonsh: no history yet\n");
                return;
            }
            exp = sh_history_get(entries);
            if (line[2] != '\0' && line[2] != ' ')
            {
                sh_puts("moonsh: use `!!` alone or `!n`\n");
                return;
            }
        }
        else
        {
            int64_t n = 0;
            if (shell_eval_expr(line + 1, &n) != 0 || n <= 0)
            {
                sh_puts("moonsh: use `!!` or `!n` (n >= 1)\n");
                return;
            }
            exp = sh_history_get((int)n);
            if (!exp)
            {
                sh_puts("moonsh: no such history entry\n");
                return;
            }
        }
        sh_puts(exp);
        sh_putc('\n');
        sh_history_add(exp);
        shell_exec_line(exp);
        return;
    }

    sh_history_add(line);

    /* Variable expansion is deferred to each simple command (below) so that
     * `export X=1; echo $X` and `cmd; echo $?` observe fresh values.  Work on
     * a mutable copy of the raw line: quotes must survive the split scans. */
    char exp_line[SHELL_LINE_MAX];
    vfs_strcpy(exp_line, line, sizeof(exp_line));

    /* Split on semicolons ';' outside quotes */
    char *cmd_ptr = exp_line;
    while (*cmd_ptr)
    {
        char *semicolon = cmd_ptr;
        int in_q = 0;
        while (*semicolon)
        {
            if (*semicolon == '\'' || *semicolon == '\"')
            {
                if (in_q == *semicolon)
                    in_q = 0;
                else if (in_q == 0)
                    in_q = *semicolon;
            }
            else if (!in_q && *semicolon == ';')
            {
                break;
            }
            semicolon++;
        }
        if (*semicolon == ';')
            *semicolon++ = '\0';

        /* Check for pipe '|' outside quotes (and not ||) */
        char *pipe_sym = NULL;
        in_q = 0;
        for (char *s = cmd_ptr; *s; s++)
        {
            if (*s == '\'' || *s == '\"')
            {
                if (in_q == *s)
                    in_q = 0;
                else if (in_q == 0)
                    in_q = *s;
            }
            else if (!in_q && *s == '|' && *(s + 1) != '|' && (s == cmd_ptr || *(s - 1) != '|'))
            {
                pipe_sym = s;
                break;
            }
        }

        if (pipe_sym)
        {
            *pipe_sym++ = '\0';

            /* Collect all pipe segments (quote-aware) so a | b | c ...
             * chains left-to-right. Segments share two alternating
             * buffers: seg i reads the buffer seg i-1 wrote, so input
             * is never clobbered by its own stage's output. */
            char *segs[SHELL_ARGS_MAX];
            int nseg = 0;
            segs[nseg++] = cmd_ptr;
            segs[nseg++] = pipe_sym;
            {
                int in_q2 = 0;
                for (char *s = pipe_sym; *s && nseg < SHELL_ARGS_MAX; s++)
                {
                    if (*s == '\'' || *s == '\"')
                    {
                        if (in_q2 == *s)
                            in_q2 = 0;
                        else if (in_q2 == 0)
                            in_q2 = *s;
                    }
                    else if (!in_q2 && *s == '|' && *(s + 1) != '|' &&
                             (s == pipe_sym || *(s - 1) != '|'))
                    {
                        *s = '\0';
                        segs[nseg++] = s + 1;
                    }
                }
            }

            shell_out_t old_out = sh_out_active;
            const char *stage_in = NULL;
            int stage_in_len = 0;
            for (int si = 0; si < nseg; si++)
            {
                int last = (si == nseg - 1);
                char *stage_buf = (si % 2 == 0) ? sh_pipe_buffer : sh_pipe_buffer2;
                if (!last)
                {
                    /* Intermediate stage: capture output */
                    sh_out_active.mode = OUT_BUFFER;
                    sh_out_active.buf = stage_buf;
                    sh_out_active.buf_pos = 0;
                    sh_out_active.buf_max = sizeof(sh_pipe_buffer);
                    stage_buf[0] = '\0';
                }
                else
                {
                    /* Final stage: normal destination (TTY / redirection) */
                    sh_out_active = old_out;
                }
                sh_stdin_data = stage_in;
                sh_stdin_len = stage_in_len;
                sh_stdin_pos = 0;

                char stage_exp[SHELL_LINE_MAX];
                sh_expand_vars(segs[si], stage_exp, sizeof(stage_exp));
                shell_exec_single_cmd(stage_exp);

                if (!last)
                {
                    stage_in_len = sh_out_active.buf_pos;
                    stage_in = stage_buf;
                    sh_pipe_len = stage_in_len;
                }
            }
            sh_out_active = old_out;
            sh_stdin_data = NULL;
            sh_stdin_len = 0;
        }
        else
        {
            char stage_exp[SHELL_LINE_MAX];
            sh_expand_vars(cmd_ptr, stage_exp, sizeof(stage_exp));
            shell_exec_single_cmd(stage_exp);
        }

        cmd_ptr = semicolon;
    }
}

/* Feed chunk helper for compatibility with tests */
static char sh_feed_buf[SHELL_LINE_MAX];
static unsigned sh_feed_len = 0;

int sh_feed(const char *chunk, unsigned n)
{
    if (!chunk || n > 16u)
        return -1;
    int dispatched = 0;
    for (unsigned i = 0; i < n; i++)
    {
        if (sh_feed_len >= (unsigned)SHELL_LINE_MAX - 1u)
        {
            sh_feed_len = 0;
            sh_feed_buf[0] = '\0';
            sh_puts("SH: line too long\n");
            return -1;
        }
        sh_feed_buf[sh_feed_len++] = chunk[i];
        if (chunk[i] == '\n')
        {
            sh_feed_buf[sh_feed_len - 1u] = '\0';
            shell_exec_line(sh_feed_buf);
            sh_feed_buf[0] = '\0';
            sh_feed_len = 0;
            dispatched++;
        }
    }
    return dispatched;
}

#endif /* SHELL_CORE_H */
