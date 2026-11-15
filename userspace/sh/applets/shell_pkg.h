/* userspace/sh/applets/shell_pkg.h - moonsh package manager.
 *
 * A package is ONE text file in /repo: `<name>.pkg`. Header lines
 * (NAME / VERSION / DESC) describe it, then one or more FILE sections carry
 * the payload. Everything after a `FILE <path>` line - blank lines and lines
 * starting with '#' included - is that file's body, verbatim, until the next
 * FILE line:
 *
 *   NAME hello
 *   VERSION 1.0
 *   DESC print a greeting
 *   FILE /pkg/bin/hello
 *   echo hello from the hello package
 *   FILE /pkg/share/hello.txt
 *   installed by pkg
 *
 * `pkg install <name>` writes each body into the VFS and records
 * `<name> <version> <path>` in /pkg/db, one line per file; `pkg remove`
 * deletes those paths and drops the records. Installed commands are shell
 * scripts: the dispatcher sources /pkg/bin/<name> when no builtin matches, so
 * a package adds commands without the kernel loading code from the VFS
 * (SPAWN only takes an initrd index - see kernel/syscall_proc.c).
 *
 * A repo file is untrusted input. Every FILE path must be absolute, inside
 * /pkg/, free of "." / ".." components and short enough for a VFS name. The
 * whole manifest is validated and every node is created BEFORE a byte of
 * payload is written, so a rejected package installs nothing (and a partial
 * failure rolls back the nodes it made). Every buffer write is bounded.
 */
#ifndef SHELL_PKG_H
#define SHELL_PKG_H

/* Defined in shell_core.h (this header is included above it). */
static inline int cmd_source(int argc, char **argv);

#define PKG_TOKEN_MAX 24
#define PKG_MAX_FILES 8
#define PKG_ROOT "/pkg"
#define PKG_DB "/pkg/db"
#define PKG_BIN "/pkg/bin"
#define PKG_REPO "/repo"

/* Single-threaded scratch. moonsh has one shell thread and no preemption of
 * it, so the package buffers live here instead of on a 16 KB user stack: a
 * 1 KB manifest + copy each would otherwise overflow it (that fault is what
 * "the shell dies on the first pkg command" was). pkg_manifest and pkg_work
 * are separate because install parses a copy of what it just read. */
static char pkg_manifest[VFS_FILE_MAX];
static char pkg_work[VFS_FILE_MAX];
static char pkg_out[VFS_FILE_MAX];
static char pkg_paths[PKG_MAX_FILES][VFS_PATH_MAX];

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

#endif /* SHELL_PKG_H */
