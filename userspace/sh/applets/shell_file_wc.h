/*
 * shell_file_wc.h - wc applet.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_WC_H
#define SHELL_FILE_WC_H

/* wc.c counter: newlines, words (isspace-split), longest line. */
static inline void sh_wc_count(const char *data, int len, unsigned long *lines,
                               unsigned long *words, unsigned long *maxline)
{
    unsigned long li = 0, wo = 0, ml = 0, cur = 0;
    int in_word = 0;
    for (int i = 0; i < len; i++)
    {
        char c = data[i];
        if (c == '\n')
        {
            li++;
            if (cur > ml)
                ml = cur;
            cur = 0;
        }
        else
        {
            cur++;
        }
        if (c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r')
            in_word = 0;
        else if (!in_word)
        {
            wo++;
            in_word = 1;
        }
    }
    if (cur > ml)
        ml = cur; /* unterminated trailing line still counts for -L */
    *lines = li;
    *words = wo;
    *maxline = ml;
}

/* wc.c row: selected columns in l/w/c/m/L order, then name (if any). */
static inline void sh_wc_print(unsigned long lines, unsigned long words, unsigned long bytes,
                               unsigned long maxline, int opt_l, int opt_w, int opt_c, int opt_m,
                               int opt_L, const char *name)
{
    int p = 0;
    if (opt_l)
    {
        sh_print_ulong(lines);
        p = 1;
    }
    if (opt_w)
    {
        if (p)
            sh_putc(' ');
        sh_print_ulong(words);
        p = 1;
    }
    if (opt_c)
    {
        if (p)
            sh_putc(' ');
        sh_print_ulong(bytes);
        p = 1;
    }
    if (opt_m)
    {
        if (p)
            sh_putc(' ');
        sh_print_ulong(bytes); /* ramfs is byte-oriented: chars == bytes */
        p = 1;
    }
    if (opt_L)
    {
        if (p)
            sh_putc(' ');
        sh_print_ulong(maxline);
        p = 1;
    }
    if (name)
    {
        if (p)
            sh_putc(' ');
        sh_puts(name);
    }
    sh_putc('\n');
}

static inline int cmd_wc(int argc, char **argv)
{
    int opt_l = 0, opt_w = 0, opt_c = 0, opt_m = 0, opt_L = 0;
    int start = 1;
    while (start < argc)
    {
        const char *a = argv[start];
        if (a[0] != '-' || a[1] == '\0' || vfs_strcmp(a, "-") == 0)
            break;
        if (vfs_strcmp(a, "--") == 0)
        {
            start++;
            break;
        }
        for (int k = 1; a[k]; k++)
        {
            switch (a[k])
            {
            case 'l':
                opt_l = 1;
                break;
            case 'w':
                opt_w = 1;
                break;
            case 'c':
                opt_c = 1;
                break;
            case 'm':
                opt_m = 1;
                break;
            case 'L':
                opt_L = 1;
                break;
            default:
                return sh_unknown_opt("wc", a[k]);
            }
        }
        start++;
    }
    if (!opt_l && !opt_w && !opt_c && !opt_m && !opt_L)
        opt_l = opt_w = opt_c = 1; /* wc.c default: -lwc (never -L) */

    unsigned long t_lines = 0, t_words = 0, t_bytes = 0, t_max = 0;
    int nsuccess = 0;
    int rc = 0;

    if (start >= argc)
    {
        /* Stdin default (open_or_warn_stdin pattern). */
        const char *data = sh_stdin_data ? sh_stdin_data : "";
        int len = sh_stdin_data ? sh_cat_stdin_len() : 0;
        unsigned long li, wo, ml;
        sh_wc_count(data, len, &li, &wo, &ml);
        sh_wc_print(li, wo, (unsigned long)len, ml, opt_l, opt_w, opt_c, opt_m, opt_L, NULL);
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
            data = sh_stdin_data ? sh_stdin_data : "";
            len = sh_stdin_data ? sh_cat_stdin_len() : 0;
            dname = "-";
        }
        else
        {
            char resolved[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));
            int idx = vfs_find(resolved);
            if (idx < 0)
            {
                sh_file_error("wc", argv[i], "No such file or directory");
                rc = 1;
                continue;
            }
            if (vfs_nodes[idx].is_dir)
            {
                sh_file_error("wc", argv[i], "Is a directory");
                rc = 1;
                continue;
            }
            len = vfs_read_file(idx, file_buf, sizeof(file_buf));
            if (len < 0)
            {
                sh_file_error("wc", argv[i], "No such file or directory");
                rc = 1;
                continue;
            }
            data = file_buf;
            dname = argv[i];
        }
        unsigned long li, wo, ml;
        sh_wc_count(data, len, &li, &wo, &ml);
        sh_wc_print(li, wo, (unsigned long)len, ml, opt_l, opt_w, opt_c, opt_m, opt_L, dname);
        t_lines += li;
        t_words += wo;
        t_bytes += (unsigned long)len;
        if (ml > t_max)
            t_max = ml;
        nsuccess++;
    }
    if (nsuccess > 1) /* wc.c: total row for multi-file input */
        sh_wc_print(t_lines, t_words, t_bytes, t_max, opt_l, opt_w, opt_c, opt_m, opt_L, "total");
    return rc;
}

#endif /* SHELL_FILE_WC_H */
