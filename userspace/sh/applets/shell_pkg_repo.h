/*
 * shell_pkg_repo.h - repository entry lookup in /repo.
 *
 * Verbatim split from shell_pkg.h; included only by shell_pkg.h in the
 * shell single-TU build. Not standalone: shares pkg scratch buffers and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_PKG_REPO_H
#define SHELL_PKG_REPO_H

/* ---- repo access ---- */

static inline int pkg_repo_find(const char *name)
{
    char file[PKG_TOKEN_MAX + 8];
    char path[VFS_PATH_MAX];
    int k = 0;
    if (!pkg_name_ok(name))
        return -1;
    while (name[k] && k + 6 < (int)sizeof(file)) /* bound: 24 */
    {
        file[k] = name[k];
        k++;
    }
    if (name[k])
        return -1;
    file[k++] = '.';
    file[k++] = 'p';
    file[k++] = 'k';
    file[k++] = 'g';
    file[k] = '\0';
    if (!pkg_join(path, (int)sizeof(path), PKG_REPO "/", file))
        return -1;
    return vfs_find(path);
}

#endif /* SHELL_PKG_REPO_H */
