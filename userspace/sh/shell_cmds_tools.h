/*
 * shell_cmds_tools.h - text, encoding and calculator applets.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_CMDS_TOOLS_H
#define SHELL_CMDS_TOOLS_H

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

#endif /* SHELL_CMDS_TOOLS_H */
