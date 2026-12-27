/*
 * shell_file_ls.h - ls applet.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_LS_H
#define SHELL_FILE_LS_H

/*
 * cmd_ls (BusyBox 1_36_stable coreutils/ls.c compat).
 *
 * Mimics ls.c option handling: combined shorts parsed into an option
 * bitmask (getopt32-style), then precedence resolved explicitly: `-d`
 * cancels `-R`, and `-C`/`-x`/`-l`/`-1` are last-wins (ls.c `:C-xl:x-Cl`,
 * `:C-1:1-C`); `-n`/`-g` imply `-l` upstream but ramfs has no uid/gid so
 * they stay rejected here. Display follows the splitdnarray/scan_one_dir
 * split: each operand is stated once (single vfs_find per entry,
 * my_stat-style), files print before directories, per-path errors
 * continue with an accumulated exit code (G.exit_code pattern), and
 * recursion never descends into "." / ".." (SPLIT_SUBDIR).
 *
 * Deliberate deviations: one entry per line only (no column layout, so
 * -C/-x/-1 render identically); directory names always carry trailing
 * '/' (legacy moonsh display old tests rely on), so -F/-p are accepted
 * but change nothing (ramfs has no executables to mark with '*');
 * -A == -a because ramfs stores no "." / ".." entries (spec Sec 3).
 */
enum
{
    LS_OPT_ALL = 1u << 0,      /* -a: show dotfiles */
    LS_OPT_ALMOST = 1u << 1,   /* -A: dotfiles minus . / .. */
    LS_OPT_HUMAN = 1u << 2,    /* -h: human sizes (with -l) */
    LS_OPT_RECUR = 1u << 3,    /* -R: recursive */
    LS_OPT_DIR = 1u << 4,      /* -d: list dirs themselves */
    LS_OPT_CLASSIFY = 1u << 5, /* -F: accepted, '/' always shown */
    LS_OPT_SLASH = 1u << 6,    /* -p: accepted, '/' always shown */
    LS_OPT_REVERSE = 1u << 7,  /* -r: reverse sort order */
    LS_OPT_SIZE = 1u << 8,     /* -S: sort by size */
    LS_OPT_TIME = 1u << 9,     /* -t: sort by mtime */
};

static inline int sh_ls_show(const char *name, int show_hidden)
{
    if (!show_hidden && name[0] == '.')
        return 0;
    return 1;
}

/* sortcmp-style comparator over VFS node indices (ls.c: sort by size,
 * time, or name with -r inversion; ties always break by name). */
static inline int sh_ls_cmp(int a, int b, unsigned opts)
{
    long dif = 0;
    if (opts & LS_OPT_SIZE)
    {
        /* Largest first (ls.c: dif = d2->size - d1->size). */
        if (vfs_nodes[a].size != vfs_nodes[b].size)
            dif = (vfs_nodes[a].size < vfs_nodes[b].size) ? 1 : -1;
    }
    else if (opts & LS_OPT_TIME)
    {
        /* Newest first (ls.c: dif = d2->time - d1->time). */
        if (vfs_nodes[a].mtime != vfs_nodes[b].mtime)
            dif = (vfs_nodes[a].mtime < vfs_nodes[b].mtime) ? 1 : -1;
    }
    if (dif == 0)
        dif = (long)vfs_strcmp(vfs_nodes[a].name, vfs_nodes[b].name);
    if (opts & LS_OPT_REVERSE)
        dif = -dif;
    return (dif > 0) ? 1 : (dif < 0) ? -1 : 0;
}

static inline void sh_ls_print(int idx, int opt_l, int opt_h)
{
    if (opt_l)
    {
        sh_puts(vfs_nodes[idx].is_dir ? "drwxr-xr-x " : "-rw-r--r-- ");
        sh_puts("1 root root ");
        if (opt_h)
            sh_print_size(vfs_nodes[idx].size);
        else
            sh_print_ulong(vfs_nodes[idx].size);
        sh_puts(" ");
    }
    sh_puts(vfs_nodes[idx].name);
    if (vfs_nodes[idx].is_dir)
        sh_putc('/');
    sh_putc('\n');
}

/* One /bin entry: a hard link to the multi-call image, so the mode string
 * always carries the execute bits and the size is the shared inode's. */
static inline void sh_ls_print_bin(const char *name, int opt_l, int opt_h)
{
    if (opt_l)
    {
        sh_puts("-rwxr-xr-x ");
        sh_puts("2 root root "); /* image + this name share the inode */
        if (opt_h)
            sh_print_size((uint32_t)VFS_BIN_IMAGE_BYTES);
        else
            sh_print_ulong(VFS_BIN_IMAGE_BYTES);
        sh_puts(" ");
    }
    sh_puts(name);
    sh_putc('\n');
}

/* Append the applet catalog to a directory listing. /bin has no children in
 * vfs_nodes[] on purpose (see shell_binfs.h), so readdir is where the store
 * becomes visible. Catalog order is registration order, which follows the
 * builtin table; -r inverts it, matching the name sort above closely enough
 * that `ls -r /bin` is the reverse of `ls /bin`. */
static inline void sh_ls_list_bin(int opt_l, int opt_h, unsigned opts)
{
    int n = vfs_bin_count();
    int reverse = (opts & LS_OPT_REVERSE) != 0;
    for (int k = 0; k < n; k++)
    {
        int slot = reverse ? (n - 1 - k) : k;
        const char *name = vfs_bin_name(slot);
        if (name)
            sh_ls_print_bin(name, opt_l, opt_h);
    }
}

static inline void sh_ls_list_dir(int pidx, int show_hidden, int opt_l, int opt_h, unsigned opts)
{
    int members[VFS_MAX_NODES];
    int nmem = 0;
    for (int i = 0; i < VFS_MAX_NODES; i++)
    {
        if (!vfs_nodes[i].in_use)
            continue;
        if (vfs_nodes[i].parent_idx == (uint16_t)pidx && i != pidx)
        {
            if (!sh_ls_show(vfs_nodes[i].name, show_hidden))
                continue;
            members[nmem++] = i;
        }
    }
    /* dnsort-style: insertion sort by sortcmp order (tiny N). */
    for (int i = 1; i < nmem; i++)
    {
        int cur = members[i];
        int j = i - 1;
        while (j >= 0 && sh_ls_cmp(members[j], cur, opts) > 0)
        {
            members[j + 1] = members[j];
            j--;
        }
        members[j + 1] = cur;
    }
    for (int i = 0; i < nmem; i++)
        sh_ls_print(members[i], opt_l, opt_h);
    if (vfs_is_bin_dir(pidx))
        sh_ls_list_bin(opt_l, opt_h, opts);
    if (nmem == 0 && opt_l && !vfs_is_bin_dir(pidx))
    {
        sh_puts("(empty)\n");
    }
}

static inline void sh_ls_recurse(const char *disp, int pidx, int show_hidden, int opt_l, int opt_h,
                                 unsigned opts)
{
    int members[VFS_MAX_NODES];
    int nmem = 0;
    for (int i = 0; i < VFS_MAX_NODES; i++)
    {
        if (!vfs_nodes[i].in_use)
            continue;
        if (vfs_nodes[i].parent_idx != (uint16_t)pidx || i == pidx)
            continue;
        if (vfs_strcmp(vfs_nodes[i].name, ".") == 0 || vfs_strcmp(vfs_nodes[i].name, "..") == 0)
            continue; /* SPLIT_SUBDIR: never descend into . / .. */
        if (!vfs_nodes[i].is_dir)
            continue;
        if (!sh_ls_show(vfs_nodes[i].name, show_hidden))
            continue;
        members[nmem++] = i;
    }
    for (int m = 1; m < nmem; m++)
    {
        int cur = members[m];
        int j = m - 1;
        while (j >= 0 && sh_ls_cmp(members[j], cur, opts) > 0)
        {
            members[j + 1] = members[j];
            j--;
        }
        members[j + 1] = cur;
    }
    for (int m = 0; m < nmem; m++)
    {
        int i = members[m];
        char child[VFS_PATH_MAX];
        vfs_strcpy(child, disp, sizeof(child));
        if (child[vfs_strlen(child) - 1] != '/')
            vfs_strcat(child, "/", sizeof(child));
        vfs_strcat(child, vfs_nodes[i].name, sizeof(child));
        sh_putc('\n');
        sh_puts(child);
        sh_puts(":\n");
        sh_ls_list_dir(i, show_hidden, opt_l, opt_h, opts);
        sh_ls_recurse(child, i, show_hidden, opt_l, opt_h, opts);
    }
}

static inline int cmd_ls(int argc, char **argv)
{
    unsigned opts = 0;
    char fmt = '1'; /* last-wins display selector: 'C', 'x', 'l', '1' */
    const char *paths[VFS_MAX_NODES];
    int npaths = 0;
    int opts_done = 0;

    for (int i = 1; i < argc; i++)
    {
        if (!opts_done && argv[i][0] == '-' && argv[i][1] != '\0' && vfs_strcmp(argv[i], "--") != 0)
        {
            for (int k = 1; argv[i][k]; k++)
            {
                switch (argv[i][k])
                {
                case 'l':
                    fmt = 'l';
                    break;
                case 'C':
                    fmt = 'C';
                    break;
                case 'x':
                    fmt = 'x';
                    break;
                case '1':
                    fmt = '1';
                    break;
                case 'a':
                    opts |= LS_OPT_ALL;
                    break;
                case 'A':
                    opts |= LS_OPT_ALMOST;
                    break;
                case 'h':
                    opts |= LS_OPT_HUMAN;
                    break;
                case 'R':
                    opts |= LS_OPT_RECUR;
                    break;
                case 'd':
                    opts |= LS_OPT_DIR;
                    break;
                case 'F':
                    opts |= LS_OPT_CLASSIFY;
                    break;
                case 'p':
                    opts |= LS_OPT_SLASH;
                    break;
                case 'r':
                    opts |= LS_OPT_REVERSE;
                    break;
                case 'S':
                    opts |= LS_OPT_SIZE;
                    break;
                case 't':
                    opts |= LS_OPT_TIME;
                    break;
                default:
                    return sh_unknown_opt("ls", argv[i][k]);
                }
            }
        }
        else if (!opts_done && vfs_strcmp(argv[i], "--") == 0)
        {
            opts_done = 1;
        }
        else if (npaths < VFS_MAX_NODES)
        {
            paths[npaths++] = argv[i];
        }
    }

    if (opts & LS_OPT_DIR)
        opts &= ~LS_OPT_RECUR; /* -d cancels -R (ls.c) */

    int show_hidden = (opts & (LS_OPT_ALL | LS_OPT_ALMOST)) != 0;
    int opt_l = (fmt == 'l');
    int opt_h = (opts & LS_OPT_HUMAN) != 0;
    /* -F/-p need no further action: dirs always show '/' (see sh_ls_print),
       ramfs has no executables to mark. */

    if (npaths == 0)
    {
        paths[npaths++] = ".";
    }

    /* my_stat-style: state each operand exactly once. A /bin/<util> operand
     * has no vfs_nodes[] slot (the catalog is the directory), so it resolves
     * through vfs_bin_path and is stat'ed from the shared image inode. */
    int pidx[VFS_MAX_NODES];
    int bslot[VFS_MAX_NODES];
    char resolved[VFS_PATH_MAX];
    for (int n = 0; n < npaths; n++)
    {
        vfs_resolve_path(sh_cwd, paths[n], resolved, sizeof(resolved));
        pidx[n] = vfs_find(resolved);
        bslot[n] = -1;
        if (pidx[n] < 0)
        {
            const char *applet = vfs_bin_path(resolved);
            if (applet)
                bslot[n] = vfs_bin_lookup(applet);
        }
    }

    /* splitdnarray-style: count files vs dirs; errors fail this pass. */
    int rc = 0, nfiles = 0, ndirs = 0;
    for (int n = 0; n < npaths; n++)
    {
        if (pidx[n] < 0 && bslot[n] < 0)
        {
            sh_file_error("ls", paths[n], "No such file or directory");
            rc = 1;
        }
        else if (pidx[n] >= 0 && (!vfs_nodes[pidx[n]].is_dir || (opts & LS_OPT_DIR)))
        {
            nfiles++;
        }
        else if (pidx[n] < 0)
        {
            nfiles++; /* /bin/<util>: always a plain file */
        }
        else
        {
            ndirs++;
        }
    }

    /* Files first, no headers (splitdnarray display order). */
    for (int n = 0; n < npaths; n++)
    {
        if (pidx[n] < 0)
        {
            if (bslot[n] >= 0)
                sh_ls_print_bin(vfs_bin_name(bslot[n]), opt_l, opt_h);
            continue;
        }
        if (vfs_nodes[pidx[n]].is_dir && (opts & LS_OPT_DIR))
        {
            sh_puts(paths[n]); /* -d: list the dir itself as given */
            sh_putc('\n');
        }
        else if (!vfs_nodes[pidx[n]].is_dir)
        {
            sh_ls_print(pidx[n], opt_l, opt_h);
        }
    }

    /* Then one listing per directory; headers when ambiguous. */
    int multi = (nfiles + ndirs) > 1;
    int first = (nfiles == 0);
    for (int n = 0; n < npaths; n++)
    {
        if (pidx[n] < 0 || !vfs_nodes[pidx[n]].is_dir || (opts & LS_OPT_DIR))
            continue;
        if (multi || (opts & LS_OPT_RECUR))
        {
            if (!first)
                sh_putc('\n');
            sh_puts(paths[n]);
            sh_puts(":\n");
        }
        first = 0;
        sh_ls_list_dir(pidx[n], show_hidden, opt_l, opt_h, opts);
        if (opts & LS_OPT_RECUR)
            sh_ls_recurse(paths[n], pidx[n], show_hidden, opt_l, opt_h, opts);
    }
    return rc;
}

#endif /* SHELL_FILE_LS_H */
