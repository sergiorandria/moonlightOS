/*
 * shell_filters_core.h - filter input resolution, line table and comparison helpers.
 *
 * Verbatim split from shell_filters.h; included only by that header in
 * the shell single-TU build. Not standalone: shares shell engine state,
 * VFS access and filter helpers defined before the include site.
 */
#ifndef SHELL_FILTERS_CORE_H
#define SHELL_FILTERS_CORE_H

/* ============================================================================
 * Line / byte filters (sort, uniq, strings)
 *
 * These read a named file or the pipe/stdin buffer.  The line table is static
 * (it must outlive the sort loop); the /proc read buffer is a caller stack
 * frame so the 32-page image window does not pay for it.
 * ========================================================================== */
#define SH_FILTER_MAX_LINES 64
static const char *sh_filter_lines[SH_FILTER_MAX_LINES];
static int sh_filter_lens[SH_FILTER_MAX_LINES];

/* Resolve the filter input: a named file, else the pipe buffer.  Returns NULL
 * if a named file is missing/unreadable; *out_len gets the byte length.
 * `fbuf` is only used for synthesised /proc files; regular files are read in
 * place from their VFS node, keeping this off the 4 KiB shell stack and out
 * of .bss (the user image window is a hard 32 pages). */
static inline SH_NOINLINE const char *sh_filter_input(int argc, char **argv, int start, char *fbuf,
                                                      int fbuf_sz, int *out_len)
{
    *out_len = 0;
    if (start >= argc)
    {
        *out_len = sh_stdin_data ? sh_stdin_len : 0;
        return sh_stdin_data ? sh_stdin_data : "";
    }
    char resolved[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, argv[start], resolved, sizeof(resolved));
    int idx = vfs_find(resolved);
    if (idx < 0 || vfs_nodes[idx].is_dir)
        return NULL;
    int pidx = vfs_nodes[idx].parent_idx;
    if (pidx >= 0 && vfs_strcmp(vfs_nodes[pidx].name, "proc") == 0)
    {
        int len = vfs_read_file(idx, fbuf, fbuf_sz);
        if (len < 0)
            return NULL;
        *out_len = len;
        return fbuf;
    }
    *out_len = (int)vfs_nodes[idx].size;
    return vfs_nodes[idx].data;
}

/* Split `data` into lines (newline excluded) into the static table. */
static inline SH_NOINLINE int sh_filter_split(const char *data, int len)
{
    int n = 0, i = 0;
    while (i < len && n < SH_FILTER_MAX_LINES)
    {
        int s = i;
        while (i < len && data[i] != '\n')
            i++;
        sh_filter_lines[n] = data + s;
        sh_filter_lens[n] = i - s;
        n++;
        if (i < len)
            i++; /* skip '\n' */
    }
    return n;
}

static inline SH_NOINLINE int sh_line_eq(const char *a, int alen, const char *b, int blen)
{
    if (alen != blen)
        return 0;
    for (int i = 0; i < alen; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

/* Leading integer, for sort -n (0 when the line has no number). */
static inline SH_NOINLINE long sh_line_num(const char *s, int len)
{
    int i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    int neg = 0;
    if (i < len && (s[i] == '-' || s[i] == '+'))
    {
        neg = (s[i] == '-');
        i++;
    }
    long v = 0;
    while (i < len && s[i] >= '0' && s[i] <= '9')
    {
        v = v * 10 + (s[i] - '0');
        i++;
    }
    return neg ? -v : v;
}

static inline SH_NOINLINE int sh_cmp_line(const char *a, int alen, const char *b, int blen, int numeric)
{
    if (numeric)
    {
        long va = sh_line_num(a, alen);
        long vb = sh_line_num(b, blen);
        if (va < vb)
            return -1;
        if (va > vb)
            return 1;
        return 0;
    }
    int n = alen < blen ? alen : blen;
    for (int i = 0; i < n; i++)
    {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca != cb)
            return ca < cb ? -1 : 1;
    }
    if (alen == blen)
        return 0;
    return alen < blen ? -1 : 1;
}

#endif /* SHELL_FILTERS_CORE_H */
