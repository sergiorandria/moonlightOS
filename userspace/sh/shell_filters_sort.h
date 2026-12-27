/*
 * shell_filters_sort.h - sort and uniq applets.
 *
 * Verbatim split from shell_filters.h; included only by that header in
 * the shell single-TU build. Not standalone: shares shell engine state,
 * VFS access and filter helpers defined before the include site.
 */
#ifndef SHELL_FILTERS_SORT_H
#define SHELL_FILTERS_SORT_H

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

#endif /* SHELL_FILTERS_SORT_H */
