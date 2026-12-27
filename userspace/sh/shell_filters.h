/*
 * shell_filters.h - line and byte filter applets.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_FILTERS_H
#define SHELL_FILTERS_H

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


#endif /* SHELL_FILTERS_H */
