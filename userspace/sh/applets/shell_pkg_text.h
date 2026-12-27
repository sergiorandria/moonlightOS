/*
 * shell_pkg_text.h - bounded text helpers, name/path validation and mkdirs.
 *
 * Verbatim split from shell_pkg.h; included only by shell_pkg.h in the
 * shell single-TU build. Not standalone: shares pkg scratch buffers and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_PKG_TEXT_H
#define SHELL_PKG_TEXT_H

/* ---- small text helpers (no libc in the shell) ---- */

static inline int pkg_is_space(char c) { return c == ' ' || c == '\t'; }

/* Copy one whitespace-delimited word from *pp into out (bounded), then skip
 * the whitespace. Returns the word length (which may exceed max-1: callers
 * treat that as "too long" and reject). */
static inline int pkg_word(const char **pp, char *out, int max)
{
    const char *p = *pp;
    int n = 0;
    while (pkg_is_space(*p))
        p++;
    while (*p && !pkg_is_space(*p))
    {
        if (n + 1 < max)
            out[n] = *p;
        n++;
        p++;
    }
    if (max > 0)
        out[n < max ? n : max - 1] = '\0';
    while (pkg_is_space(*p))
        p++;
    *pp = p;
    return n;
}

static inline int pkg_prefix(const char *s, const char *prefix)
{
    while (*prefix)
    {
        if (*s != *prefix)
            return 0;
        s++;
        prefix++;
    }
    return 1;
}

/* A package name is one short token of plain filename characters. */
static inline int pkg_name_ok(const char *name)
{
    int n = 0;
    if (!name || !name[0])
        return 0;
    for (const char *p = name; *p; p++) /* bound: PKG_TOKEN_MAX */
    {
        if (*p == '/' || *p == '.' || *p == ' ' || *p == '\t' || *p == '\\')
            return 0;
        if (++n >= PKG_TOKEN_MAX)
            return 0;
    }
    return 1;
}

/* An install path must be absolute, inside /pkg/, with no "." or ".."
 * component, no empty component and a name that fits a VFS entry. */
static inline int pkg_path_ok(const char *path)
{
    const char *p = path + 5; /* first component char after "/pkg/" */
    int comp = 0;
    if (!pkg_prefix(path, PKG_ROOT "/"))
        return 0;
    for (; *p; p++) /* bound: VFS_PATH_MAX */
    {
        if (*p == '/')
        {
            if (comp == 0)
                return 0; /* "//" or a trailing "/" */
            comp = 0;
            continue;
        }
        if (comp == 0 &&
            ((p[0] == '.' && (p[1] == '/' || p[1] == '\0')) ||
             (p[0] == '.' && p[1] == '.' && (p[2] == '/' || p[2] == '\0'))))
            return 0;
        if (++comp >= VFS_NAME_MAX)
            return 0;
    }
    return comp > 0;
}

/* Build "<a>/<b>" into out (bounded). 1 on success, 0 when it does not fit. */
static inline int pkg_join(char *out, int max, const char *a, const char *b)
{
    int k = 0;
    while (*a && k + 1 < max) /* bound: max */
        out[k++] = *a++;
    if (*a)
        return 0;
    while (*b && k + 1 < max) /* bound: max */
        out[k++] = *b++;
    out[k] = '\0';
    return *b == '\0';
}

/* mkdir -p for an absolute path. */
static inline int pkg_mkdirs(const char *path)
{
    char buf[VFS_PATH_MAX];
    int n = 0;
    while (path[n] && n + 1 < (int)sizeof(buf)) /* bound: VFS_PATH_MAX */
    {
        buf[n] = path[n];
        n++;
    }
    buf[n] = '\0';
    if (path[n] != '\0')
        return -1;
    for (int i = 1; i < n; i++) /* bound: VFS_PATH_MAX */
    {
        if (buf[i] != '/')
            continue;
        buf[i] = '\0';
        if (vfs_find(buf) < 0 && vfs_create_node(buf, 1) < 0)
            return -1;
        buf[i] = '/';
    }
    return 0;
}

#endif /* SHELL_PKG_TEXT_H */
