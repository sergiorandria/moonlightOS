/*
 * shell_file_fs.h - filesystem tree helpers, touch and write.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_FS_H
#define SHELL_FILE_FS_H

/*
 * Task 6 shared helpers (BusyBox 1_36_stable coreutils/cp.c, mv.c, rm.c,
 * mkdir.c, touch.c compat).
 *
 * - Multi-operand loops continue on error with an accumulated exit code
 *   (the G.exit_code pattern shared by cp.c/mv.c/rm.c): one bad operand
 *   still processes the rest and returns 1.
 * - `-i` interactivity has no tty prompt plumbing on ramfs (spec Sec 7):
 *   `-i` declines the operation without a tty; `-f` overrides `-i`.
 *   Host tests have no tty, so `-i` always declines there.
 * - Deliberate deviations: no uid/gid/mode preservation, no symlinks
 *   (ramfs has none), whole-file VFS_FILE_MAX buffering instead of
 *   copy_file_chunk streaming (ramfs bound).
 */

/* Basename of a resolved absolute path (no allocation, caller buffer). */
static inline void sh_base_name(const char *res, char *out, int max)
{
    int len = vfs_strlen(res);
    int s = len;
    while (s > 0 && res[s - 1] != '/')
        s--;
    vfs_strcpy(out, res + s, max);
    if (out[0] == '\0')
        vfs_strcpy(out, "/", max);
}

/* Recursive copy of node src_res onto dst_res (cp.c copy_dir/file core).
 * Files are created-or-truncated at dst; dirs are created-or-merged.
 * Returns 0 on success, -1 on any failure (nodes exhausted, type clash). */
static inline int sh_cp_tree(const char *src_res, const char *dst_res)
{
    int sidx = vfs_find(src_res);
    if (sidx < 0)
        return -1;
    if (!vfs_nodes[sidx].is_dir)
    {
        int didx = vfs_find(dst_res);
        if (didx < 0)
        {
            didx = vfs_create_node(dst_res, 0);
            if (didx < 0)
                return -1;
        }
        else if (vfs_nodes[didx].is_dir)
        {
            return -1;
        }
        char buf[VFS_FILE_MAX];
        int len = vfs_read_file(sidx, buf, sizeof(buf));
        if (len < 0)
            return -1;
        if (vfs_write_file(didx, buf, len, 0) < 0)
            return -1;
        return 0;
    }
    int didx = vfs_find(dst_res);
    if (didx < 0)
    {
        didx = vfs_create_node(dst_res, 1);
        if (didx < 0)
            return -1;
    }
    else if (!vfs_nodes[didx].is_dir)
    {
        return -1;
    }
    /* New nodes parent to didx, never to sidx, so index enumeration is stable. */
    for (int i = 0; i < VFS_MAX_NODES; i++)
    {
        if (!vfs_nodes[i].in_use || vfs_nodes[i].parent_idx != (uint16_t)sidx || i == sidx)
            continue;
        char cs[VFS_PATH_MAX], cd[VFS_PATH_MAX];
        vfs_strcpy(cs, src_res, sizeof(cs));
        if (cs[vfs_strlen(cs) - 1] != '/')
            vfs_strcat(cs, "/", sizeof(cs));
        vfs_strcat(cs, vfs_nodes[i].name, sizeof(cs));
        vfs_strcpy(cd, dst_res, sizeof(cd));
        if (cd[vfs_strlen(cd) - 1] != '/')
            vfs_strcat(cd, "/", sizeof(cd));
        vfs_strcat(cd, vfs_nodes[i].name, sizeof(cd));
        if (sh_cp_tree(cs, cd) != 0)
            return -1;
    }
    return 0;
}

/* Recursive removal by resolved path (rm.c remove_dir / mv.c cleanup core).
 * Refuses the root node. Returns 0 on success, -1 on any failure. */
static inline int sh_rm_tree(const char *res)
{
    int idx = vfs_find(res);
    if (idx <= 0)
        return -1;
    if (vfs_nodes[idx].is_dir)
    {
        for (int i = 0; i < VFS_MAX_NODES; i++)
        {
            if (!vfs_nodes[i].in_use || vfs_nodes[i].parent_idx != (uint16_t)idx || i == idx)
                continue;
            char child[VFS_PATH_MAX];
            vfs_strcpy(child, res, sizeof(child));
            if (child[vfs_strlen(child) - 1] != '/')
                vfs_strcat(child, "/", sizeof(child));
            vfs_strcat(child, vfs_nodes[i].name, sizeof(child));
            if (sh_rm_tree(child) != 0)
                return -1;
        }
    }
    return vfs_unlink_node(res);
}

/* mkdir -p core (mkdir.c --parents core): create every missing ancestor in
 * order. Pre-existing dirs succeed; a pre-existing non-dir fails.
 * Returns 0 on success, -1 on failure. */
static inline int sh_mkdir_p(const char *res)
{
    int f = vfs_find(res);
    if (f >= 0)
        return vfs_nodes[f].is_dir ? 0 : -1;
    char prefix[VFS_PATH_MAX];
    int len = vfs_strlen(res);
    for (int i = 1; i <= len; i++)
    {
        if (res[i] != '/' && res[i] != '\0')
            continue;
        int k;
        for (k = 0; k < i && k < VFS_PATH_MAX - 1; k++)
            prefix[k] = res[k];
        prefix[k] = '\0';
        if (prefix[0] == '\0')
            continue;
        int pf = vfs_find(prefix);
        if (pf < 0)
        {
            if (vfs_create_node(prefix, 1) < 0)
                return -1;
        }
        else if (!vfs_nodes[pf].is_dir)
        {
            return -1;
        }
    }
    return vfs_find(res) >= 0 ? 0 : -1;
}

static inline int cmd_touch(int argc, char **argv)
{
    /* touch.c: only -c (do not create) in Phase 1; no-create skips missing
     * files silently. Unknown options use the getopt32-style path. */
    int no_create = 0;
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
            if (argv[start][k] == 'c')
                no_create = 1;
            else
                return sh_unknown_opt("touch", argv[start][k]);
        }
        start++;
    }
    if (start >= argc)
    {
        sh_puts("usage: touch [-c] FILE...\n");
        return 2;
    }
    int rc = 0; /* continue-on-error across operands (rm.c/cp.c pattern) */
    for (int i = start; i < argc; i++)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));
        int idx = vfs_find(resolved);
        if (idx >= 0)
        {
            vfs_nodes[idx].mtime = vfs_get_time();
        }
        else if (!no_create)
        {
            if (vfs_create_node(resolved, 0) < 0)
            {
                sh_file_error("touch", argv[i], "No such file or directory");
                rc = 1;
            }
        }
    }
    return rc;
}

/* One hex digit, or -1. */
static inline int sh_hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/*
 * cmd_write: create/overwrite (or append to) a file.
 *
 *   write [-a] [-x] <file> <text...>
 *
 * -a appends instead of truncating; -x reads <text...> as hex bytes, which is
 * how the GUI editor commits a page: a hex payload carries newlines, quotes and
 * runs of spaces through the shell's space-separated argv without quoting
 * rules getting in the way. In text mode the arguments are joined with single
 * spaces (the plain `write f hello world` form) and the escapes \n, \t and \\
 * are expanded, also for a quoted argument - sh_tokenize strips the quotes but
 * does not interpret escapes, so expanding them here is what makes
 * `write /doc.txt "a\nb"` a two-line file.
 */
static inline int cmd_write(int argc, char **argv)
{
    int append = 0, hex = 0, start = 1, opts_done = 0;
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
            else if (argv[start][k] == 'x')
                hex = 1;
            else
                return sh_unknown_opt("write", argv[start][k]);
        }
        start++;
    }
    if (argc < start + 2)
    {
        sh_puts("usage: write [-a] [-x] <file> <text...>\n");
        return 2;
    }
    char resolved[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, argv[start], resolved, sizeof(resolved));

    int idx = vfs_find(resolved);
    if (idx < 0)
    {
        idx = vfs_create_node(resolved, 0);
        if (idx < 0)
        {
            sh_puts("write: cannot create ");
            sh_puts(argv[start]);
            sh_putc('\n');
            return 1;
        }
    }
    if (vfs_nodes[idx].is_dir)
    {
        sh_file_error("write", argv[start], "Is a directory");
        return 1;
    }

    char content[VFS_FILE_MAX];
    int pos = 0;
    if (hex)
    {
        for (int i = start + 1; i < argc; i++)
        {
            const char *s = argv[i];
            while (*s)
            {
                int hi = sh_hex_digit(s[0]);
                int lo = s[1] ? sh_hex_digit(s[1]) : -1;
                if (hi < 0 || lo < 0)
                {
                    sh_puts("write: invalid hex payload\n");
                    return 1;
                }
                if (pos < VFS_FILE_MAX - 1)
                    content[pos++] = (char)((hi << 4) | lo);
                s += 2;
            }
        }
    }
    else
    {
        /* Join text arguments, expanding \n \t and \\ as they are copied. */
        for (int i = start + 1; i < argc; i++)
        {
            const char *s = argv[i];
            while (*s && pos < VFS_FILE_MAX - 2)
            {
                if (*s == '\\' && s[1] == 'n')
                {
                    content[pos++] = '\n';
                    s += 2;
                }
                else if (*s == '\\' && s[1] == 't')
                {
                    content[pos++] = '\t';
                    s += 2;
                }
                else if (*s == '\\' && s[1] == '\\')
                {
                    content[pos++] = '\\';
                    s += 2;
                }
                else
                {
                    content[pos++] = *s++;
                }
            }
            if (i < argc - 1 && pos < VFS_FILE_MAX - 2)
                content[pos++] = ' ';
        }
    }
    content[pos] = '\0';

    int w = vfs_write_file(idx, content, pos, append);
    sh_puts("wrote ");
    sh_print_ulong((unsigned long)(w < 0 ? 0 : w));
    sh_puts(" bytes to ");
    sh_puts(argv[start]);
    sh_putc('\n');
    return 0;
}

#endif /* SHELL_FILE_FS_H */
