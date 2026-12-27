/*
 * shell_pkg_db.h - package database records in /pkg/db.
 *
 * Verbatim split from shell_pkg.h; included only by shell_pkg.h in the
 * shell single-TU build. Not standalone: shares pkg scratch buffers and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_PKG_DB_H
#define SHELL_PKG_DB_H

/* ---- the package database: /pkg/db, "<name> <version> <path>" per line ---- */

static inline int pkg_db_find(const char *name, char *out, int max)
{
    int idx = vfs_find(PKG_DB);
    int len;
    char *line;
    if (idx < 0)
        return -1;
    len = vfs_read_file(idx, pkg_manifest, (int)sizeof(pkg_manifest));
    if (len <= 0)
        return -1;
    line = pkg_manifest;
    while (*line)
    {
        char *end = line;
        char got[PKG_TOKEN_MAX];
        const char *p = line;
        while (*end && *end != '\n')
            end++;
        {
            char saved = *end;
            *end = '\0';
            if (pkg_word(&p, got, (int)sizeof(got)) > 0 && vfs_strcmp(got, name) == 0)
            {
                if (out)
                {
                    int k = 0;
                    while (k + 1 < max && line[k]) /* bound: max */
                    {
                        out[k] = line[k];
                        k++;
                    }
                    out[k] = '\0';
                }
                return 0;
            }
            *end = saved;
        }
        line = *end ? end + 1 : end;
    }
    return -1;
}

static inline int pkg_db_add(const char *name, const char *version, const char *path)
{
    int idx = vfs_find(PKG_DB);
    char line[VFS_PATH_MAX + PKG_TOKEN_MAX * 2 + 4];
    const char *parts[3];
    int k = 0;
    if (idx < 0)
    {
        if (pkg_mkdirs(PKG_ROOT) < 0)
            return -1;
        idx = vfs_create_node(PKG_DB, 0);
        if (idx < 0)
            return -1;
    }
    parts[0] = name;
    parts[1] = version;
    parts[2] = path;
    for (int i = 0; i < 3; i++) /* bound: 3 */
    {
        for (int j = 0; parts[i][j] && k + 2 < (int)sizeof(line); j++) /* bound: part */
            line[k++] = parts[i][j];
        if (i < 2)
            line[k++] = ' ';
    }
    line[k++] = '\n';
    line[k] = '\0';
    return vfs_write_file(idx, line, k, 1) == k ? 0 : -1;
}

/* Remove every record of one package; returns how many were dropped. */
static inline int pkg_db_drop(const char *name)
{
    int idx = vfs_find(PKG_DB);
    int len, o = 0, dropped = 0;
    char *line;
    if (idx < 0)
        return 0;
    len = vfs_read_file(idx, pkg_manifest, (int)sizeof(pkg_manifest));
    if (len <= 0)
        return 0;
    line = pkg_manifest;
    while (*line)
    {
        char *end = line;
        char got[PKG_TOKEN_MAX];
        const char *p = line;
        char saved;
        while (*end && *end != '\n')
            end++;
        saved = *end;
        *end = '\0';
        if (pkg_word(&p, got, (int)sizeof(got)) > 0 && vfs_strcmp(got, name) == 0)
        {
            dropped++;
        }
        else
        {
            for (char *c = line; c < end && o + 2 < (int)sizeof(pkg_out); c++) /* bound: FILE */
                pkg_out[o++] = *c;
            if (o + 1 < (int)sizeof(pkg_out))
                pkg_out[o++] = '\n';
        }
        *end = saved;
        line = saved ? end + 1 : end;
    }
    pkg_out[o] = '\0';
    vfs_write_file(idx, pkg_out, o, 0);
    return dropped;
}

#endif /* SHELL_PKG_DB_H */
