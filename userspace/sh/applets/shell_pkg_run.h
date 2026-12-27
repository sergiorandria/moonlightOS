/*
 * shell_pkg_run.h - run an installed shell-script command.
 *
 * Verbatim split from shell_pkg.h; included only by shell_pkg.h in the
 * shell single-TU build. Not standalone: shares pkg scratch buffers and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_PKG_RUN_H
#define SHELL_PKG_RUN_H

/* Run an installed command: /pkg/bin/<name> is a shell script, so running it
 * is sourcing it in the current shell - no process is created, because SPAWN
 * only takes an initrd index. Returns 0 when the file existed and ran, and
 * -1 when there is no such installed command (the caller then reports
 * "unknown command"). */
static inline int pkg_run(const char *name)
{
    char path[VFS_PATH_MAX];
    char *src_argv[2];
    int idx;
    if (!pkg_name_ok(name))
        return -1;
    if (!pkg_join(path, (int)sizeof(path), PKG_BIN "/", name))
        return -1;
    idx = vfs_find(path);
    if (idx < 0 || vfs_nodes[idx].is_dir)
        return -1;
    src_argv[0] = (char *)name; /* cmd_source reads argv[1] only */
    src_argv[1] = path;
    return cmd_source(2, src_argv) == 0 ? 0 : 1;
}

#endif /* SHELL_PKG_RUN_H */
