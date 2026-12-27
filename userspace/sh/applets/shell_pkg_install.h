/*
 * shell_pkg_install.h - manifest install and remove.
 *
 * Verbatim split from shell_pkg.h; included only by shell_pkg.h in the
 * shell single-TU build. Not standalone: shares pkg scratch buffers and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_PKG_INSTALL_H
#define SHELL_PKG_INSTALL_H

/* ---- install / remove ---- */

/* Validate `buf` and install it. quiet suppresses the success line.
 * Returns 0 on success, 1 on a rejected package (a reason is printed). */
static inline int pkg_install_buf(const char *buf, int len, int quiet)
{
    char name[PKG_TOKEN_MAX] = "";
    char version[PKG_TOKEN_MAX] = "";
    int path_off[PKG_MAX_FILES];
    int path_len[PKG_MAX_FILES];
    int npaths = 0;
    char *work = pkg_work;
    char *line;

    if (len <= 0 || len >= VFS_FILE_MAX)
    {
        sh_puts("pkg: manifest too large\n");
        return 1;
    }
    for (int i = 0; i < len; i++) /* bound: FILE_MAX */
        work[i] = buf[i];
    work[len] = '\0';

    /* Pass 1: header (before the first FILE) + section table. */
    line = work;
    while (*line)
    {
        char *end = line;
        char saved;
        while (*end && *end != '\n')
            end++;
        saved = *end;
        *end = '\0';

        if (npaths == 0)
        {
            if (pkg_prefix(line, "NAME "))
            {
                const char *p = line + 5;
                if (pkg_word(&p, name, (int)sizeof(name)) >= PKG_TOKEN_MAX ||
                    !pkg_name_ok(name))
                {
                    sh_puts("pkg: bad NAME\n");
                    return 1;
                }
            }
            else if (pkg_prefix(line, "VERSION "))
            {
                const char *p = line + 8;
                if (pkg_word(&p, version, (int)sizeof(version)) >= PKG_TOKEN_MAX)
                {
                    sh_puts("pkg: bad VERSION\n");
                    return 1;
                }
            }
            else if (pkg_prefix(line, "DESC "))
            {
                /* informational only: the line is echoed by `pkg info` */
            }
            else if (!pkg_prefix(line, "FILE "))
            {
                if (line[0] != '\0' && line[0] != '#')
                {
                    sh_puts("pkg: unknown header line\n");
                    return 1;
                }
                goto next; /* blank or comment before the payload */
            }
            /* FILE falls through to the section-start block below. */
        }
        if (pkg_prefix(line, "FILE "))
        {
            const char *p = line + 5;
            if (npaths >= PKG_MAX_FILES)
            {
                sh_puts("pkg: too many FILE sections\n");
                return 1;
            }
            if (pkg_word(&p, pkg_paths[npaths], VFS_PATH_MAX) >= VFS_PATH_MAX ||
                !pkg_path_ok(pkg_paths[npaths]))
            {
                sh_puts("pkg: bad FILE path (must be under /pkg/, no . or ..)\n");
                return 1;
            }
            for (int j = 0; j < npaths; j++) /* bound: 8 */
                if (vfs_strcmp(pkg_paths[j], pkg_paths[npaths]) == 0)
                {
                    sh_puts("pkg: duplicate FILE path\n");
                    return 1;
                }
            path_off[npaths] = (int)(end + 1 - work);
            path_len[npaths] = 0;
            npaths++;
        }
        else if (npaths > 0)
        {
            /* Part of the newest body: blank lines and '#' included. */
            path_len[npaths - 1] += (int)(end - line) + 1;
        }
    next:
        *end = saved;
        line = saved ? end + 1 : end;
    }

    if (!name[0])
    {
        sh_puts("pkg: no NAME line\n");
        return 1;
    }
    if (npaths == 0)
    {
        sh_puts("pkg: no FILE sections\n");
        return 1;
    }

    /* Pass 2: create every node first, so a failure leaves nothing behind. */
    {
        int made[PKG_MAX_FILES + 2];
        int nmade = 0;
        int failed = 0;
        for (int i = 0; i < npaths && !failed; i++) /* bound: 8 */
        {
            if (pkg_mkdirs(pkg_paths[i]) < 0)
                failed = 1;
            else if (vfs_find(pkg_paths[i]) < 0)
            {
                int ni = vfs_create_node(pkg_paths[i], 0);
                if (ni < 0)
                    failed = 1;
                else if (nmade < (int)(sizeof(made) / sizeof(made[0])))
                    made[nmade++] = ni;
            }
        }
        if (failed)
        {
            for (int i = 0; i < nmade; i++) /* bound: made */
                vfs_unlink_node(vfs_nodes[made[i]].name); /* best effort */
            sh_puts("pkg: cannot create the package files (VFS full?)\n");
            return 1;
        }
    }

    /* Pass 3: write the bodies and record them. */
    for (int i = 0; i < npaths; i++) /* bound: 8 */
    {
        int idx = vfs_find(pkg_paths[i]);
        if (idx < 0)
        {
            sh_puts("pkg: lost a file mid-install\n");
            return 1;
        }
        vfs_write_file(idx, buf + path_off[i], path_len[i], 0);
        if (pkg_db_add(name, version[0] ? version : "0", pkg_paths[i]) < 0)
        {
            sh_puts("pkg: database write failed\n");
            return 1;
        }
    }

    if (!quiet)
    {
        sh_puts("pkg: installed ");
        sh_puts(name);
        if (version[0])
        {
            sh_puts(" ");
            sh_puts(version);
        }
        sh_puts(" (");
        sh_print_ulong((unsigned long)npaths);
        sh_puts(npaths == 1 ? " file)\n" : " files)\n");
    }
    return 0;
}

static inline int pkg_install(const char *name, int quiet)
{
    int len, idx;
    if (!pkg_name_ok(name))
    {
        sh_puts("pkg: bad package name\n");
        return 1;
    }
    if (pkg_db_find(name, NULL, 0) == 0)
    {
        sh_puts("pkg: already installed: ");
        sh_puts(name);
        sh_puts(" (pkg remove first)\n");
        return 1;
    }
    idx = pkg_repo_find(name);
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
    return pkg_install_buf(pkg_manifest, len, quiet);
}

static inline int pkg_remove(const char *name)
{
    int idx = vfs_find(PKG_DB);
    int len;
    if (!pkg_name_ok(name))
    {
        sh_puts("pkg: bad package name\n");
        return 1;
    }
    if (pkg_db_find(name, NULL, 0) < 0)
    {
        sh_puts("pkg: not installed: ");
        sh_puts(name);
        sh_puts("\n");
        return 1;
    }
    len = idx >= 0 ? vfs_read_file(idx, pkg_manifest, (int)sizeof(pkg_manifest)) : 0;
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
                if (pkg_word(&p, path, (int)sizeof(path)) < VFS_PATH_MAX && pkg_path_ok(path))
                    vfs_unlink_node(path);
            }
            *end = saved;
            line = saved ? end + 1 : end;
        }
    }
    pkg_db_drop(name);
    sh_puts("pkg: removed ");
    sh_puts(name);
    sh_puts("\n");
    return 0;
}

#endif /* SHELL_PKG_INSTALL_H */
