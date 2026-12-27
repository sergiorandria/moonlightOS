/*
 * shell_file_cp.h - cp applet and recursive copy helper.
 *
 * Verbatim split from shell_file_mutate.h; included only by that header
 * in the shell single-TU build. Not standalone: shares shell engine
 * primitives and filesystem helpers defined before the include site.
 */
#ifndef SHELL_FILE_CP_H
#define SHELL_FILE_CP_H

/*
 * cmd_cp (BusyBox 1_36_stable coreutils/cp.c compat).
 *
 * Mimics cp.c operand handling: `-r`/`-R` copy directories recursively,
 * `-f` overwrites and overrides `-i`, `-i` declines overwrites without a
 * tty (spec Sec 7); a directory source without `-r` is omitted with the
 * upstream `-r not specified` notice; multiple sources require the last
 * operand to be a directory; a directory destination takes the source
 * basename. Each source continues on error with an accumulated exit code
 * (G.exit_code pattern in cp.c).
 *
 * Deliberate deviations: no -a/-d/-p/-L attribute handling (ramfs has no
 * modes/symlinks); unknown flags rejected (usage error 2).
 */
static inline int sh_cp_one(const char *src_given, const char *src_res, const char *dst_given,
                            const char *dst_res, int opt_f, int opt_i, int opt_r)
{
    int sidx = vfs_find(src_res);
    if (sidx < 0)
    {
        sh_file_error("cp", src_given, "No such file or directory");
        return 1;
    }
    if (vfs_nodes[sidx].is_dir && !opt_r)
    {
        sh_puts("cp: -r not specified; omitting directory '");
        sh_puts(src_given);
        sh_puts("'\n");
        return 1;
    }
    char target[VFS_PATH_MAX];
    vfs_strcpy(target, dst_res, sizeof(target));
    int didx = vfs_find(target);
    if (didx >= 0 && vfs_nodes[didx].is_dir)
    {
        char base[VFS_NAME_MAX];
        sh_base_name(src_res, base, sizeof(base));
        if (target[vfs_strlen(target) - 1] != '/')
            vfs_strcat(target, "/", sizeof(target));
        vfs_strcat(target, base, sizeof(target));
    }
    if (vfs_strcmp(src_res, target) == 0)
    {
        sh_puts("cp: '");
        sh_puts(src_given);
        sh_puts("' and '");
        sh_puts(dst_given);
        sh_puts("' are the same file\n");
        return 1;
    }
    if (vfs_nodes[sidx].is_dir)
    {
        int sl = vfs_strlen(src_res);
        if (vfs_strncmp(target, src_res, sl) == 0 && target[sl] == '/')
        {
            sh_puts("cp: cannot copy a directory, '");
            sh_puts(src_given);
            sh_puts("', into itself, '");
            sh_puts(dst_given);
            sh_puts("'\n");
            return 1;
        }
    }
    didx = vfs_find(target);
    if (didx >= 0 && !vfs_nodes[didx].is_dir && opt_i && !opt_f)
        return 0; /* -i declines the overwrite without a tty (spec Sec 7) */
    if (sh_cp_tree(src_res, target) != 0)
    {
        sh_puts("cp: cannot create '");
        sh_puts(dst_given);
        sh_puts("'\n");
        return 1;
    }
    return 0;
}

static inline int cmd_cp(int argc, char **argv)
{
    int opt_f = 0, opt_i = 0, opt_r = 0;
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
            char o = argv[start][k];
            if (o == 'f')
                opt_f = 1;
            else if (o == 'i')
                opt_i = 1;
            else if (o == 'r' || o == 'R')
                opt_r = 1;
            else
                return sh_unknown_opt("cp", o);
        }
        start++;
    }
    int nops = argc - start;
    if (nops < 2)
    {
        sh_puts("usage: cp [-fiRr] SOURCE... DEST\n");
        return 2;
    }
    if (nops > 2)
    {
        char dr[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[argc - 1], dr, sizeof(dr));
        int didx = vfs_find(dr);
        if (didx < 0 || !vfs_nodes[didx].is_dir)
        {
            sh_puts("cp: target '");
            sh_puts(argv[argc - 1]);
            sh_puts("': Not a directory\n");
            return 1;
        }
        int rc = 0;
        for (int i = start; i < argc - 1; i++)
        {
            char sr[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[i], sr, sizeof(sr));
            if (sh_cp_one(argv[i], sr, argv[argc - 1], dr, opt_f, opt_i, opt_r) != 0)
                rc = 1;
        }
        return rc;
    }
    char sr[VFS_PATH_MAX], dr[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, argv[start], sr, sizeof(sr));
    vfs_resolve_path(sh_cwd, argv[start + 1], dr, sizeof(dr));
    return sh_cp_one(argv[start], sr, argv[start + 1], dr, opt_f, opt_i, opt_r);
}

#endif /* SHELL_FILE_CP_H */
