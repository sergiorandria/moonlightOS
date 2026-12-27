/*
 * shell_file_mutate.h - rm, cp, mv, mkdir and rmdir applets.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_MUTATE_H
#define SHELL_FILE_MUTATE_H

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

/*
 * cmd_mv (BusyBox 1_36_stable coreutils/mv.c compat).
 *
 * Mimics mv.c: `-f` overwrites and overrides `-i`, `-i` declines
 * overwrites without a tty (spec Sec 7); multiple sources require the
 * last operand to be a directory; a directory destination takes the
 * source basename. ramfs has no rename syscall, so move = sh_cp_tree
 * copy + source removal (rm.c sh_rm_tree for directories). Each source
 * continues on error with an accumulated exit code (G.exit_code pattern
 * in mv.c). Missing sources fail upfront under the mv prog name.
 *
 * Deliberate deviations: copy+unlink instead of rename() (same VFS, no
 * cross-device move); no -n (no-clobber) flag in Phase 1.
 */
static inline int sh_mv_one(const char *src_given, const char *src_res, const char *dst_given,
                            const char *dst_res, int opt_f, int opt_i)
{
    /* BusyBox mv.c: missing src fails upfront under the mv prog name. */
    int sidx = vfs_find(src_res);
    if (sidx < 0)
    {
        sh_file_error("mv", src_given, "No such file or directory");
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
        sh_puts("mv: '");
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
            sh_puts("mv: cannot move a directory, '");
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
        sh_puts("mv: cannot create '");
        sh_puts(dst_given);
        sh_puts("'\n");
        return 1;
    }
    int r = vfs_nodes[sidx].is_dir ? sh_rm_tree(src_res) : vfs_unlink_node(src_res);
    if (r != 0)
    {
        sh_file_error("mv", src_given, "Cannot remove source file");
        return 1;
    }
    return 0;
}

static inline int cmd_mv(int argc, char **argv)
{
    int opt_f = 0, opt_i = 0;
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
            else
                return sh_unknown_opt("mv", o);
        }
        start++;
    }
    int nops = argc - start;
    if (nops < 2)
    {
        sh_puts("usage: mv [-fi] SOURCE... DEST\n");
        return 2;
    }
    if (nops > 2)
    {
        char dr[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[argc - 1], dr, sizeof(dr));
        int didx = vfs_find(dr);
        if (didx < 0 || !vfs_nodes[didx].is_dir)
        {
            sh_puts("mv: target '");
            sh_puts(argv[argc - 1]);
            sh_puts("': Not a directory\n");
            return 1;
        }
        int rc = 0;
        for (int i = start; i < argc - 1; i++)
        {
            char sr[VFS_PATH_MAX];
            vfs_resolve_path(sh_cwd, argv[i], sr, sizeof(sr));
            if (sh_mv_one(argv[i], sr, argv[argc - 1], dr, opt_f, opt_i) != 0)
                rc = 1;
        }
        return rc;
    }
    char sr[VFS_PATH_MAX], dr[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, argv[start], sr, sizeof(sr));
    vfs_resolve_path(sh_cwd, argv[start + 1], dr, sizeof(dr));
    return sh_mv_one(argv[start], sr, argv[start + 1], dr, opt_f, opt_i);
}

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

#endif /* SHELL_FILE_MUTATE_H */
