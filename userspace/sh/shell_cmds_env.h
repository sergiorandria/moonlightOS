/*
 * shell_cmds_env.h - test, environment, alias and session applets.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_CMDS_ENV_H
#define SHELL_CMDS_ENV_H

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

#endif /* SHELL_CMDS_ENV_H */
