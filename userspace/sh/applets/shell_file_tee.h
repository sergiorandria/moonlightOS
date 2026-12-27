/*
 * shell_file_tee.h - tee applet.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_TEE_H
#define SHELL_FILE_TEE_H

/*
 * cmd_tee (BusyBox 1_36_stable coreutils/tee.c compat).
 *
 * Mimics tee.c: `-a` appends instead of truncating, `-i` is accepted as
 * a no-op (no signals on ramfs), stdin is echoed to stdout and copied
 * to every FILE operand. Pipe-stdin length uses the exact engine
 * count via sh_cat_stdin_len() (guarded-restore fix, no fallback).
 * Per-file failures continue with an accumulated
 * exit code; with no operands stdin is echoed and nothing is stored.
 */
static inline int cmd_tee(int argc, char **argv)
{
    int append = 0;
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
            if (argv[start][k] == 'a')
                append = 1;
            else if (argv[start][k] == 'i')
                continue; /* accepted no-op: no signals on ramfs */
            else
                return sh_unknown_opt("tee", argv[start][k]);
        }
        start++;
    }

    const char *data = sh_stdin_data;
    int len = sh_stdin_data ? sh_cat_stdin_len() : 0;

    int fds[SHELL_ARGS_MAX];
    int nfiles = 0;
    int rc = 0;
    for (int i = start; i < argc && nfiles < SHELL_ARGS_MAX; i++)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));

        int idx = vfs_find(resolved);
        if (idx < 0)
            idx = vfs_create_node(resolved, 0);
        if (idx < 0)
        {
            sh_file_error("tee", argv[i], "No such file or directory");
            rc = 1;
            continue;
        }
        if (vfs_nodes[idx].is_dir)
        {
            sh_file_error("tee", argv[i], "Is a directory");
            rc = 1;
            continue;
        }
        if (!append)
        {
            vfs_nodes[idx].size = 0;
            vfs_nodes[idx].data[0] = '\0';
        }
        fds[nfiles++] = idx;
    }

    if (data && len > 0)
    {
        for (int k = 0; k < len; k++)
            sh_putc(data[k]);
        for (int f = 0; f < nfiles; f++)
            vfs_write_file(fds[f], data, len, append);
    }
    return rc;
}

#endif /* SHELL_FILE_TEE_H */
