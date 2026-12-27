/*
 * shell_file_mkdir.h - mkdir and rmdir applets.
 *
 * Verbatim split from shell_file_mutate.h; included only by that header
 * in the shell single-TU build. Not standalone: shares shell engine
 * primitives and filesystem helpers defined before the include site.
 */
#ifndef SHELL_FILE_MKDIR_H
#define SHELL_FILE_MKDIR_H

/*
 * cmd_mkdir (BusyBox 1_36_stable coreutils/mkdir.c compat).
 *
 * Mimics mkdir.c --parents: `-p` creates every missing ancestor in order
 * (sh_mkdir_p) and treats pre-existing directories as success; without
 * `-p` a single vfs_create_node is attempted so a missing parent fails.
 * Multi-operand loop continues on error with an accumulated exit code.
 */
static inline int cmd_mkdir(int argc, char **argv)
{
    int start = 1;
    int p_opt = 0;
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
            if (argv[start][k] == 'p')
                p_opt = 1;
            else
                return sh_unknown_opt("mkdir", argv[start][k]);
        }
        start++;
    }
    if (start >= argc)
    {
        sh_puts("usage: mkdir [-p] <dir...>\n");
        return 2;
    }
    int rc = 0;
    for (int i = start; i < argc; i++)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));
        if (p_opt)
        {
            if (sh_mkdir_p(resolved) == 0)
                continue;
            int e = vfs_find(resolved);
            sh_file_error("mkdir", argv[i], e >= 0 ? "File exists" : "No such file or directory");
            rc = 1;
            continue;
        }
        int r = vfs_create_node(resolved, 1);
        if (r >= 0)
            continue;
        sh_file_error("mkdir", argv[i], r == -1 ? "File exists" : "No such file or directory");
        rc = 1;
    }
    return rc;
}

/*
 * cmd_rmdir (BusyBox 1_36_stable coreutils/rmdir.c compat).
 *
 * `-p` removes the directory then each ancestor while empty, stopping
 * silently at the first failure (best-effort on ramfs: ancestors shared
 * with other entries stay put). Multi-operand loop continues on error
 * with an accumulated exit code.
 */
static inline int cmd_rmdir(int argc, char **argv)
{
    int p_opt = 0;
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
            if (argv[start][k] == 'p')
                p_opt = 1;
            else
                return sh_unknown_opt("rmdir", argv[start][k]);
        }
        start++;
    }
    if (start >= argc)
    {
        sh_puts("usage: rmdir [-p] DIR...\n");
        return 2;
    }
    int rc = 0;
    for (int i = start; i < argc; i++)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));
        int idx = vfs_find(resolved);
        if (idx < 0 || !vfs_nodes[idx].is_dir)
        {
            sh_puts("rmdir: '");
            sh_puts(argv[i]);
            sh_puts("': Not a directory\n");
            rc = 1;
            continue;
        }
        int r = vfs_unlink_node(resolved);
        if (r != 0)
        {
            sh_puts("rmdir: failed to remove '");
            sh_puts(argv[i]);
            sh_puts("': Directory not empty\n");
            rc = 1;
            continue;
        }
        if (p_opt)
        {
            /* Best-effort ancestors: stop silently at the first failure. */
            char tmp[VFS_PATH_MAX];
            vfs_strcpy(tmp, resolved, sizeof(tmp));
            for (;;)
            {
                int last = -1;
                for (int q = 0; tmp[q]; q++)
                {
                    if (tmp[q] == '/')
                        last = q;
                }
                if (last <= 0)
                    break; /* never attempt "/" (root has no parent) */
                tmp[last] = '\0';
                if (vfs_unlink_node(tmp) != 0)
                    break;
            }
        }
    }
    return rc;
}

#endif /* SHELL_FILE_MKDIR_H */
