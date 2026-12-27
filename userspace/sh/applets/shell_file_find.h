/*
 * shell_file_find.h - find applet and fnmatch matcher.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_FIND_H
#define SHELL_FILE_FIND_H

/*
 * cmd_find (BusyBox 1_36_stable findutils/find.c compat, minimal).
 *
 * Mimics the upstream primaries `-name PAT` (fnmatch(3)-style `*`/`?`),
 * `-type f|d`, `-maxdepth N`, and `-print` (default action, accepted
 * no-op). Operands before the expression are starting points (default
 * "."); only nodes under a starting point print, at a depth relative
 * to it (root = depth 0, so -maxdepth 0 prints just the roots).
 * Bad roots and bad primaries continue/fail with an accumulated exit
 * code instead of aborting the whole walk.
 *
 * Deliberate deviations: absolute-path display (BusyBox echoes the
 * root-joined spelling); no -mindepth/-exec/-perm/-size (rejected as
 * unrecognized); no symlink handling (ramfs has none).
 */
static inline int sh_fnmatch(const char *pat, const char *str)
{
    const char *s_star = NULL;
    const char *p_star = NULL;
    while (*str)
    {
        if (*pat == '*')
        {
            p_star = ++pat;
            s_star = str;
        }
        else if (*pat == '?' || *pat == *str)
        {
            pat++;
            str++;
        }
        else if (p_star)
        {
            pat = p_star;
            str = ++s_star;
        }
        else
        {
            return 0;
        }
    }
    while (*pat == '*')
        pat++;
    return *pat == '\0';
}

static inline int cmd_find(int argc, char **argv)
{
    const char *roots[8];
    int nroots = 0;
    const char *name_filter = NULL;
    int type_filter = -1; /* 0=file, 1=dir */
    int maxdepth = -1;    /* -1: unlimited */
    int expr_start = 1;

    if (expr_start < argc && argv[expr_start][0] != '-')
    {
        roots[nroots++] = argv[expr_start++];
    }
    if (nroots == 0)
        roots[nroots++] = ".";
    for (int i = expr_start; i < argc; i++)
    {
        if (vfs_strcmp(argv[i], "-name") == 0)
        {
            if (i + 1 >= argc)
            {
                sh_puts("find: -name requires an argument\n");
                sh_puts("usage: find [PATH] [-name PAT] [-type f|d] [-maxdepth N]\n");
                return 2;
            }
            name_filter = argv[++i];
        }
        else if (vfs_strcmp(argv[i], "-type") == 0)
        {
            if (i + 1 >= argc)
            {
                sh_puts("find: -type requires an argument\n");
                sh_puts("usage: find [PATH] [-name PAT] [-type f|d] [-maxdepth N]\n");
                return 2;
            }
            i++;
            if (argv[i][0] == 'f' && argv[i][1] == '\0')
                type_filter = 0;
            else if (argv[i][0] == 'd' && argv[i][1] == '\0')
                type_filter = 1;
            else
            {
                sh_puts("find: unknown type '");
                sh_puts(argv[i]);
                sh_puts("'\n");
                return 1;
            }
        }
        else if (vfs_strcmp(argv[i], "-maxdepth") == 0)
        {
            if (i + 1 >= argc)
            {
                sh_puts("find: -maxdepth requires an argument\n");
                sh_puts("usage: find [PATH] [-name PAT] [-type f|d] [-maxdepth N]\n");
                return 2;
            }
            i++;
            long v = 0;
            if (argv[i][0] == '\0')
            {
                sh_puts("find: invalid number '");
                sh_puts(argv[i]);
                sh_puts("'\n");
                return 1;
            }
            for (int k = 0; argv[i][k]; k++)
            {
                if (argv[i][k] < '0' || argv[i][k] > '9')
                {
                    sh_puts("find: invalid number '");
                    sh_puts(argv[i]);
                    sh_puts("'\n");
                    return 1;
                }
                v = v * 10 + (argv[i][k] - '0');
                if (v > 0x3fffffffL)
                    v = 0x3fffffffL;
            }
            maxdepth = (int)v;
        }
        else if (vfs_strcmp(argv[i], "-print") == 0)
        {
            continue; /* print is the default action */
        }
        else if (argv[i][0] == '-')
        {
            sh_puts("find: unrecognized: ");
            sh_puts(argv[i]);
            sh_putc('\n');
            sh_puts("usage: find [PATH] [-name PAT] [-type f|d] [-maxdepth N]\n");
            return 2;
        }
        else if (nroots < 8)
        {
            roots[nroots++] = argv[i]; /* extra starting points */
        }
    }

    int ridx[8];
    int nridx = 0;
    int rc = 0;
    for (int r = 0; r < nroots; r++)
    {
        char rr[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, roots[r], rr, sizeof(rr));
        int f = vfs_find(rr);
        if (f < 0)
        {
            sh_file_error("find", roots[r], "No such file or directory");
            rc = 1;
            continue;
        }
        ridx[nridx++] = f;
    }
    if (nridx == 0)
        return rc;

    for (int i = 0; i < VFS_MAX_NODES; i++)
    {
        if (!vfs_nodes[i].in_use)
            continue;
        /* Containment + relative depth against any starting point. */
        int inside = 0;
        for (int r = 0; r < nridx && !inside; r++)
        {
            int d = 0, cur = i;
            while (cur != ridx[r])
            {
                if (cur == 0)
                    break;
                cur = vfs_nodes[cur].parent_idx;
                d++;
            }
            if (cur == ridx[r] && (maxdepth < 0 || d <= maxdepth))
                inside = 1;
        }
        if (!inside)
            continue;
        if (type_filter >= 0 && vfs_nodes[i].is_dir != (uint8_t)type_filter)
            continue;
        if (name_filter && !sh_fnmatch(name_filter, vfs_nodes[i].name))
            continue;

        /* Print matching path */
        if (i == 0)
            sh_puts("/\n");
        else
        {
            /* Construct path upwards */
            char pbuf[VFS_PATH_MAX];
            pbuf[0] = '\0';
            int cur = i;
            while (cur > 0)
            {
                char temp[VFS_PATH_MAX];
                vfs_strcpy(temp, "/", sizeof(temp));
                vfs_strcat(temp, vfs_nodes[cur].name, sizeof(temp));
                vfs_strcat(temp, pbuf, sizeof(temp));
                vfs_strcpy(pbuf, temp, sizeof(pbuf));
                cur = vfs_nodes[cur].parent_idx;
            }
            sh_puts(pbuf);
            sh_putc('\n');
        }
    }
    return rc;
}

#endif /* SHELL_FILE_FIND_H */
