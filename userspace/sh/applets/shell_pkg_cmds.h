/*
 * shell_pkg_cmds.h - pkg command usage and subcommands.
 *
 * Verbatim split from shell_pkg.h; included only by shell_pkg.h in the
 * shell single-TU build. Not standalone: shares pkg scratch buffers and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_PKG_CMDS_H
#define SHELL_PKG_CMDS_H

/* ---- commands ---- */

static inline void pkg_usage(void)
{
    sh_puts("usage: pkg <list|avail|info|install|remove|files> [name]\n"
            "  list     installed packages\n"
            "  avail    packages in " PKG_REPO "\n"
            "  info     describe a repo package\n"
            "  install  install a package from " PKG_REPO "\n"
            "  remove   remove an installed package\n"
            "  files    files of an installed package\n");
}

static inline int pkg_cmd_list(void)
{
    int idx = vfs_find(PKG_DB);
    char last[PKG_TOKEN_MAX] = "";
    int shown = 0;
    if (idx >= 0)
    {
        int len = vfs_read_file(idx, pkg_manifest, (int)sizeof(pkg_manifest));
        if (len > 0)
        {
            char *line = pkg_manifest;
            while (*line)
            {
                char *end = line;
                char saved;
                char got[PKG_TOKEN_MAX];
                const char *p = line;
                while (*end && *end != '\n')
                    end++;
                saved = *end;
                *end = '\0';
                if (pkg_word(&p, got, (int)sizeof(got)) > 0 && vfs_strcmp(got, last) != 0)
                {
                    char ver[PKG_TOKEN_MAX];
                    pkg_word(&p, ver, (int)sizeof(ver));
                    sh_puts(got);
                    sh_puts(" ");
                    sh_puts(ver);
                    sh_puts("\n");
                    vfs_strcpy(last, got, PKG_TOKEN_MAX);
                    shown++;
                }
                *end = saved;
                line = saved ? end + 1 : end;
            }
        }
    }
    if (!shown)
        sh_puts("pkg: nothing installed\n");
    return 0;
}

static inline int pkg_cmd_avail(void)
{
    int repo = vfs_find(PKG_REPO);
    int shown = 0;
    if (repo >= 0)
    {
        for (int i = 0; i < VFS_MAX_NODES; i++) /* bound: VFS_MAX_NODES */
        {
            const char *n;
            int k = 0;
            char base[PKG_TOKEN_MAX];
            int j = 0;
            if (!vfs_nodes[i].in_use || vfs_nodes[i].is_dir ||
                vfs_nodes[i].parent_idx != (uint16_t)repo)
                continue;
            n = vfs_nodes[i].name;
            while (n[k] && n[k] != '.') /* bound: NAME_MAX */
                k++;
            if (n[k] != '.' || n[k + 1] != 'p' || n[k + 2] != 'k' ||
                n[k + 3] != 'g' || n[k + 4] != '\0')
                continue;
            while (j < k && j + 1 < (int)sizeof(base)) /* bound: 24 */
            {
                base[j] = n[j];
                j++;
            }
            base[j] = '\0';
            sh_puts(base);
            sh_puts("\n");
            shown++;
        }
    }
    if (!shown)
        sh_puts("pkg: no packages in " PKG_REPO "\n");
    return 0;
}

static inline int pkg_cmd_info(const char *name)
{
    char *line;
    int files = 0;
    int idx = pkg_repo_find(name);
    int installed = pkg_db_find(name, NULL, 0) == 0;
    int len;
    if (idx < 0)
    {
        sh_puts("pkg: no such package: ");
        sh_puts(name);
        sh_puts("\n");
        return 1;
    }
    len = vfs_read_file(idx, pkg_manifest, (int)sizeof(pkg_manifest));
    if (len <= 0)
    {
        sh_puts("pkg: cannot read the repo entry\n");
        return 1;
    }
    sh_puts("name:     ");
    sh_puts(name);
    sh_puts(installed ? " (installed)\n" : "\n");
    line = pkg_manifest;
    while (*line)
    {
        char *end = line;
        char saved;
        while (*end && *end != '\n')
            end++;
        saved = *end;
        *end = '\0';
        if (pkg_prefix(line, "VERSION "))
        {
            sh_puts("version:  ");
            sh_puts(line + 8);
            sh_puts("\n");
        }
        else if (pkg_prefix(line, "DESC "))
        {
            sh_puts("desc:     ");
            sh_puts(line + 5);
            sh_puts("\n");
        }
        else if (pkg_prefix(line, "FILE "))
        {
            sh_puts("file:     ");
            sh_puts(line + 5);
            sh_puts("\n");
            files++;
        }
        *end = saved;
        line = saved ? end + 1 : end;
    }
    sh_puts("size:     ");
    sh_print_ulong((unsigned long)len);
    sh_puts(" bytes, ");
    sh_print_ulong((unsigned long)files);
    sh_puts(" file(s)\n");
    return 0;
}

static inline int pkg_cmd_files(const char *name)
{
    int idx = vfs_find(PKG_DB);
    int len;
    if (idx < 0 || pkg_db_find(name, NULL, 0) < 0)
    {
        sh_puts("pkg: not installed: ");
        sh_puts(name);
        sh_puts("\n");
        return 1;
    }
    len = vfs_read_file(idx, pkg_manifest, (int)sizeof(pkg_manifest));
    if (len > 0)
    {
        char *line = pkg_manifest;
        while (*line)
        {
            char *end = line;
            char saved;
            char got[PKG_TOKEN_MAX];
            const char *p = line;
            while (*end && *end != '\n')
                end++;
            saved = *end;
            *end = '\0';
            if (pkg_word(&p, got, (int)sizeof(got)) > 0 && vfs_strcmp(got, name) == 0)
            {
                char ver[PKG_TOKEN_MAX];
                char path[VFS_PATH_MAX];
                pkg_word(&p, ver, (int)sizeof(ver));
                if (pkg_word(&p, path, (int)sizeof(path)) < VFS_PATH_MAX)
                {
                    sh_puts(path);
                    sh_puts("\n");
                }
            }
            *end = saved;
            line = saved ? end + 1 : end;
        }
    }
    return 0;
}

static inline int cmd_pkg(int argc, char **argv)
{
    if (argc < 2)
    {
        pkg_usage();
        return 1;
    }
    if (vfs_strcmp(argv[1], "list") == 0)
        return pkg_cmd_list();
    if (vfs_strcmp(argv[1], "avail") == 0 || vfs_strcmp(argv[1], "search") == 0)
        return pkg_cmd_avail();
    if (vfs_strcmp(argv[1], "info") == 0)
    {
        if (argc < 3)
        {
            pkg_usage();
            return 1;
        }
        return pkg_cmd_info(argv[2]);
    }
    if (vfs_strcmp(argv[1], "install") == 0 || vfs_strcmp(argv[1], "add") == 0)
    {
        if (argc < 3)
        {
            pkg_usage();
            return 1;
        }
        return pkg_install(argv[2], 0);
    }
    if (vfs_strcmp(argv[1], "remove") == 0 || vfs_strcmp(argv[1], "rm") == 0)
    {
        if (argc < 3)
        {
            pkg_usage();
            return 1;
        }
        return pkg_remove(argv[2]);
    }
    if (vfs_strcmp(argv[1], "files") == 0)
    {
        if (argc < 3)
        {
            pkg_usage();
            return 1;
        }
        return pkg_cmd_files(argv[2]);
    }
    pkg_usage();
    return 1;
}

#endif /* SHELL_PKG_CMDS_H */
