/*
 * shell_file_headtail.h - head and tail applets.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_HEADTAIL_H
#define SHELL_FILE_HEADTAIL_H

/*
 * Task 5: head/tail/wc compat (BusyBox 1_36_stable coreutils/head.c,
 * coreutils/tail.c, coreutils/wc.c).
 *
 * Mimics the upstream option handling: `-n N` (lines) vs `-c N`
 * (bytes), last-wins when both are given; obsolete `-N` (first/last N
 * lines); `tail -n +N` / `tail -c +N` / bare `tail +N` count from line
 * / byte N (`from` mode); `-q` never prints multi-file headers, `-v`
 * always prints them (default: headers only when >1 operand, in the
 * `==> FILE <==` form with a blank line between files). `wc`
 * supports `-l/-w/-c/-m/-L` (default `-lwc`, never `-L`), one row per
 * file plus a `total` row for multi-file input. Stdin default follows
 * open_or_warn_stdin: no operands (or `--` alone) reads pipe stdin,
 * as does a lone `-` operand (explicit `-` prints under the `-` /
 * `standard input` name for wc / head-tail headers). Multi-file loops
 * continue on error with an accumulated exit code (G.exit_code
 * pattern) via sh_file_error; unknown options go through
 * sh_unknown_opt (return 2); unparseable counts print
 * `prog: invalid number 'X'` and return 1.
 *
 * Deliberate deviations: whole-file VFS_FILE_MAX buffering instead of
 * lseek/bb_cat streaming (ramfs bound); `wc` columns are unpadded
 * single-space (existing exact test locks `"3\n"`, not BusyBox/GNU
 * `%7lu` padding); `-m` (chars) equals `-c` (bytes) on ramfs;
 * `tail -f/-F` follow mode is rejected as an unknown option (no
 * blocking reads on ramfs); pipe-stdin length reuses the exact
 * engine count via sh_cat_stdin_len().
 */

/*
 * Strict count parser (xatoul-style): optional leading '+'/'-',
 * then digits only. Sets *is_plus for the tail `+N` from-form.
 * Returns 0 on success, -1 on empty/non-numeric text. Values clamp
 * at 2^30-1 (ramfs bound). shell_eval_expr() is NOT used here:
 * "2+2" must be an invalid number, not 4.
 */
static inline int sh_parse_count(const char *s, long *val, int *is_plus)
{
    int i = 0;
    int neg = 0;
    *is_plus = 0;
    if (!s || !s[0])
        return -1;
    if (s[0] == '+')
    {
        *is_plus = 1;
        i = 1;
    }
    else if (s[0] == '-')
    {
        neg = 1;
        i = 1;
    }
    if (s[i] == '\0')
        return -1;
    long v = 0;
    for (; s[i]; i++)
    {
        if (s[i] < '0' || s[i] > '9')
            return -1;
        v = v * 10 + (s[i] - '0');
        if (v > 0x3fffffffL)
            v = 0x3fffffffL;
    }
    *val = neg ? -v : v;
    return 0;
}

/* Multi-file header (head.c/tail.c "==> FILE <==" form). */
static inline void sh_headtail_header(const char *name, int *first)
{
    if (!(*first))
        sh_putc('\n');
    sh_puts("==> ");
    sh_puts(name);
    sh_puts(" <==\n");
    *first = 0;
}

/*
 * Shared head/tail option parser (getopt32-style over combined
 * shorts). Handles `-n/-c` with separate (`-n 5`) or attached
 * (`-n5`, `-c+3`) values, obsolete `-N`, `-q/-v`, `--`, and (tail
 * only, allow_plus) bare `+N`. On success returns 0 with *start_io
 * at the first operand; on failure the message is already printed
 * and the return value (1 invalid number, 2 usage) is the exit code.
 */
static inline int sh_headtail_opts(const char *prog, int argc, char **argv, int *start_io,
                                   int *mode_io, long *count_io, int *from_io, int *q_io, int *v_io,
                                   int allow_plus)
{
    int start = *start_io;
    while (start < argc)
    {
        const char *a = argv[start];
        if (allow_plus && a[0] == '+' && a[1] != '\0')
        {
            long num;
            int plus;
            if (sh_parse_count(a + 1, &num, &plus) != 0)
                break; /* not a number: treat as a filename operand */
            *mode_io = 'n';
            *count_io = num;
            *from_io = 1;
            start++;
            continue;
        }
        if (a[0] != '-' || a[1] == '\0' || vfs_strcmp(a, "-") == 0)
            break;
        if (vfs_strcmp(a, "--") == 0)
        {
            start++;
            break;
        }
        /* Obsolete "-N": first/last N lines. */
        if (a[1] >= '0' && a[1] <= '9')
        {
            long num;
            int plus;
            if (sh_parse_count(a + 1, &num, &plus) != 0)
            {
                sh_puts(prog);
                sh_puts(": invalid number '");
                sh_puts(a + 1);
                sh_puts("'\n");
                return 1;
            }
            *mode_io = 'n';
            *count_io = num;
            *from_io = 0;
            start++;
            continue;
        }
        for (int k = 1; a[k]; k++)
        {
            char opt = a[k];
            if (opt == 'n' || opt == 'c')
            {
                const char *numstr;
                if (a[k + 1] != '\0')
                    numstr = a + k + 1; /* attached value: -n5, -c+3 */
                else
                {
                    if (start + 1 >= argc)
                    {
                        sh_puts(prog);
                        sh_puts(": option requires an argument -- '");
                        sh_putc(opt);
                        sh_puts("'\nusage: ");
                        sh_puts(prog);
                        sh_puts(" [-n N] [-c N] [-qv] [FILE]...\n");
                        return 2;
                    }
                    numstr = argv[++start];
                }
                long num;
                int plus;
                if (sh_parse_count(numstr, &num, &plus) != 0)
                {
                    sh_puts(prog);
                    sh_puts(": invalid number '");
                    sh_puts(numstr);
                    sh_puts("'\n");
                    return 1;
                }
                *mode_io = opt; /* last of -n/-c wins (head.c/tail.c) */
                *count_io = num;
                if (allow_plus)
                    *from_io = plus ? 1 : 0;
                break; /* value consumed the rest of this arg */
            }
            else if (opt == 'q')
            {
                *q_io = 1;
            }
            else if (opt == 'v')
            {
                *v_io = 1;
            }
            else
            {
                return sh_unknown_opt(prog, opt);
            }
        }
        start++;
    }
    *start_io = start;
    return 0;
}

/* head.c emit: first N lines ('n') or first N bytes ('c'). */
static inline void sh_head_emit(const char *data, int len, int mode, long count)
{
    if (mode == 'c')
    {
        long n = count;
        if (n < 0) /* head -c -N: all but last N bytes (GNU compat) */
            n = (long)len + n;
        if (n < 0)
            n = 0;
        for (long i = 0; i < n && i < len; i++)
            sh_putc(data[i]);
        return;
    }
    if (count >= 0)
    {
        long lines = 0;
        for (int i = 0; i < len && lines < count; i++)
        {
            sh_putc(data[i]);
            if (data[i] == '\n')
                lines++;
        }
        return;
    }
    /* head -n -N: all but last N lines (GNU/BusyBox compat). */
    long omit = -count;
    long total = 0;
    for (int i = 0; i < len; i++)
    {
        if (data[i] == '\n')
            total++;
    }
    if (len > 0 && data[len - 1] != '\n')
        total++; /* unterminated trailing input is a logical line */
    long keep = total - omit;
    long lines = 0;
    if (keep < 0)
        keep = 0;
    for (int i = 0; i < len && lines < keep; i++)
    {
        sh_putc(data[i]);
        if (data[i] == '\n')
            lines++;
    }
}

static inline int cmd_head(int argc, char **argv)
{
    int mode = 'n';
    long count = 10; /* default: first 10 lines (head.c) */
    int from = 0;    /* unused by head; shared parser slot */
    int opt_q = 0, opt_v = 0;
    int start = 1;
    int pr = sh_headtail_opts("head", argc, argv, &start, &mode, &count, &from, &opt_q, &opt_v, 0);
    if (pr != 0)
        return pr;

    int nfiles = argc - start;
    int show = opt_v || (!opt_q && nfiles > 1);
    int rc = 0;
    int first = 1;

    if (nfiles <= 0)
    {
        /* Stdin default (open_or_warn_stdin pattern). */
        if (sh_stdin_data)
            sh_head_emit(sh_stdin_data, sh_cat_stdin_len(), mode, count);
        return 0;
    }
    for (int i = start; i < argc; i++)
    {
        const char *data;
        int len;
        const char *dname;
        char file_buf[VFS_FILE_MAX];
        if (vfs_strcmp(argv[i], "-") == 0)
        {
            if (!sh_stdin_data)
                continue; /* bare "-" with no pipe: nothing (cat pattern) */
            data = sh_stdin_data;
            len = sh_cat_stdin_len();
            dname = "standard input";
        }
        else
        {
            char resolved[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));
            int idx = vfs_find(resolved);
            if (idx < 0)
            {
                sh_file_error("head", argv[i], "No such file or directory");
                rc = 1;
                continue;
            }
            if (vfs_nodes[idx].is_dir)
            {
                sh_file_error("head", argv[i], "Is a directory");
                rc = 1;
                continue;
            }
            len = vfs_read_file(idx, file_buf, sizeof(file_buf));
            if (len < 0)
            {
                sh_file_error("head", argv[i], "No such file or directory");
                rc = 1;
                continue;
            }
            data = file_buf;
            dname = argv[i];
        }
        if (show)
            sh_headtail_header(dname, &first);
        sh_head_emit(data, len, mode, count);
    }
    return rc;
}

/* tail.c emit: last N lines/bytes, or from line/byte N when from != 0. */
static inline void sh_tail_emit(const char *data, int len, int mode, long count, int from)
{
    if (len <= 0)
        return;
    if (mode == 'c')
    {
        if (from)
        {
            long off = count - 1; /* +N is 1-based; +0/+1 print all */
            if (off < 0)
                off = 0;
            for (long i = off; i < len; i++)
                sh_putc(data[i]);
        }
        else
        {
            long n = count < 0 ? -count : count; /* -c -N == -c N */
            for (long i = (long)len - n; i < len; i++)
            {
                if (i >= 0)
                    sh_putc(data[i]);
            }
        }
        return;
    }
    if (from)
    {
        long skip = count - 1; /* print from 1-based line `count` */
        long ln = 1;
        if (skip < 0)
            skip = 0;
        for (int i = 0; i < len; i++)
        {
            if (ln > skip)
                sh_putc(data[i]);
            if (data[i] == '\n')
                ln++;
        }
        return;
    }
    long n = count < 0 ? -count : count; /* -n -N == -n N */
    if (n <= 0)
        return;
    long total = 0;
    for (int i = 0; i < len; i++)
    {
        if (data[i] == '\n')
            total++;
    }
    if (data[len - 1] != '\n')
        total++; /* unterminated trailing input is a logical line */
    long skip = total - n;
    long ln = 0;
    if (skip < 0)
        skip = 0;
    for (int i = 0; i < len; i++)
    {
        if (ln >= skip)
            sh_putc(data[i]);
        if (data[i] == '\n')
            ln++;
    }
}

static inline int cmd_tail(int argc, char **argv)
{
    int mode = 'n';
    long count = 10; /* default: last 10 lines (tail.c) */
    int from = 0;    /* tail -n +N / -c +N / bare +N from-form */
    int opt_q = 0, opt_v = 0;
    int start = 1;
    int pr = sh_headtail_opts("tail", argc, argv, &start, &mode, &count, &from, &opt_q, &opt_v, 1);
    if (pr != 0)
        return pr;

    int nfiles = argc - start;
    int show = opt_v || (!opt_q && nfiles > 1);
    int rc = 0;
    int first = 1;

    if (nfiles <= 0)
    {
        /* Stdin default (open_or_warn_stdin pattern). */
        if (sh_stdin_data)
            sh_tail_emit(sh_stdin_data, sh_cat_stdin_len(), mode, count, from);
        return 0;
    }
    for (int i = start; i < argc; i++)
    {
        const char *data;
        int len;
        const char *dname;
        char file_buf[VFS_FILE_MAX];
        if (vfs_strcmp(argv[i], "-") == 0)
        {
            if (!sh_stdin_data)
                continue; /* bare "-" with no pipe: nothing (cat pattern) */
            data = sh_stdin_data;
            len = sh_cat_stdin_len();
            dname = "standard input";
        }
        else
        {
            char resolved[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));
            int idx = vfs_find(resolved);
            if (idx < 0)
            {
                sh_file_error("tail", argv[i], "No such file or directory");
                rc = 1;
                continue;
            }
            if (vfs_nodes[idx].is_dir)
            {
                sh_file_error("tail", argv[i], "Is a directory");
                rc = 1;
                continue;
            }
            len = vfs_read_file(idx, file_buf, sizeof(file_buf));
            if (len < 0)
            {
                sh_file_error("tail", argv[i], "No such file or directory");
                rc = 1;
                continue;
            }
            data = file_buf;
            dname = argv[i];
        }
        if (show)
            sh_headtail_header(dname, &first);
        sh_tail_emit(data, len, mode, count, from);
    }
    return rc;
}

#endif /* SHELL_FILE_HEADTAIL_H */
