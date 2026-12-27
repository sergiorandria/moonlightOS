/*
 * shell_filters_text.h - strings, seq and yes applets.
 *
 * Verbatim split from shell_filters.h; included only by that header in
 * the shell single-TU build. Not standalone: shares shell engine state,
 * VFS access and filter helpers defined before the include site.
 */
#ifndef SHELL_FILTERS_TEXT_H
#define SHELL_FILTERS_TEXT_H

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

#endif /* SHELL_FILTERS_TEXT_H */
