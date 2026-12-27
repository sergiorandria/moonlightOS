/*
 * shell_file_rm.h - rm applet.
 *
 * Verbatim split from shell_file_mutate.h; included only by that header
 * in the shell single-TU build. Not standalone: shares shell engine
 * primitives and filesystem helpers defined before the include site.
 */
#ifndef SHELL_FILE_RM_H
#define SHELL_FILE_RM_H

/*
 * cmd_rm (BusyBox 1_36_stable coreutils/rm.c compat).
 *
 * Mimics rm.c option handling: `-r`/`-R` recursive, `-f` ignores missing
 * operands and overrides `-i`, `-i` declines every removal without a tty
 * (no prompt plumbing on ramfs, spec Sec 7). Directories without `-r`
 * fail with `Is a directory` even under `-f` (upstream behavior).
 * Multi-operand loop continues on error with an accumulated exit code
 * (G.exit_code pattern in rm.c).
 *
 * Deliberate deviations: the legacy `removed <file>` line is kept on
 * success (upstream rm is silent without -v); no -d (empty-dir) flag.
 */
static inline int cmd_rm(int argc, char **argv)
{
    int force = 0;
    int recursive = 0;
    int interactive = 0;
    int start = 1;
    int opts_done = 0;

    while (start < argc && !opts_done && argv[start][0] == '-' && argv[start][1] != '\0')
    {
        if (vfs_strcmp(argv[start], "--") == 0)
        {
            opts_done = 1;
            start++;
            break;
        }
        for (int k = 1; argv[start][k]; k++)
        {
            if (argv[start][k] == 'f')
                force = 1;
            else if (argv[start][k] == 'r' || argv[start][k] == 'R')
                recursive = 1;
            else if (argv[start][k] == 'i')
                interactive = 1;
            else
                return sh_unknown_opt("rm", argv[start][k]);
        }
        start++;
    }

    if (start >= argc)
    {
        sh_puts("usage: rm [-fiRr] FILE...\n");
        return 2;
    }

    int rc = 0;
    for (int i = start; i < argc; i++)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));

        int idx = vfs_find(resolved);
        if (idx < 0)
        {
            if (force)
                continue; /* rm -f: missing operands are success (rm.c) */
            sh_file_error("rm", argv[i], "No such file or directory");
            rc = 1;
            continue;
        }
        if (interactive && !force)
            continue; /* -i declines without a tty; -f overrides (spec Sec 7) */
        if (vfs_nodes[idx].is_dir && !recursive)
        {
            sh_file_error("rm", argv[i], "Is a directory");
            rc = 1;
            continue;
        }
        int r =
            (vfs_nodes[idx].is_dir && recursive) ? sh_rm_tree(resolved) : vfs_unlink_node(resolved);
        if (r != 0 && !force)
        {
            sh_file_error("rm", argv[i], "No such file or directory");
            rc = 1;
        }
        else if (r == 0)
        {
            sh_puts("removed ");
            sh_puts(argv[i]);
            sh_putc('\n');
        }
    }
    return rc;
}

#endif /* SHELL_FILE_RM_H */
