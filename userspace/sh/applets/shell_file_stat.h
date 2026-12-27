/*
 * shell_file_stat.h - stat applet.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_STAT_H
#define SHELL_FILE_STAT_H

/*
 * cmd_stat (BusyBox 1_36_stable coreutils/stat.c compat, minimal).
 *
 * Mimics stat.c `-c FORMAT` with the Phase 1 sequences `%n` (given name),
 * `%s` (size bytes), `%F` (file type: "directory"/"regular file"), `%%`,
 * plus `\n`/`\t`/`\\` escapes. Like upstream, no trailing newline is
 * added unless the format contains one. Without `-c` the legacy
 * human-readable block is kept. Multi-operand loop continues on error
 * with an accumulated exit code.
 *
 * Deliberate deviations: no %a/%u/%g/%y (ramfs has no modes/owners and
 * mtime is ticks); no -f/-t filesystem mode.
 */
static inline void sh_stat_print_fmt(const char *fmt, const char *name, unsigned long size,
                                     int is_dir)
{
    for (; *fmt; fmt++)
    {
        if (*fmt == '%')
        {
            fmt++;
            char c = *fmt;
            if (c == '\0')
                break;
            if (c == 'n')
                sh_puts(name);
            else if (c == 's')
                sh_print_ulong(size);
            else if (c == 'F')
                sh_puts(is_dir ? "directory" : "regular file");
            else if (c == '%')
                sh_putc('%');
            else
            {
                sh_putc('%');
                sh_putc(c);
            }
        }
        else if (*fmt == '\\')
        {
            fmt++;
            char c = *fmt;
            if (c == '\0')
                break;
            if (c == 'n')
                sh_putc('\n');
            else if (c == 't')
                sh_putc('\t');
            else if (c == '\\')
                sh_putc('\\');
            else
            {
                sh_putc('\\');
                sh_putc(c);
            }
        }
        else
        {
            sh_putc(*fmt);
        }
    }
}

static inline int cmd_stat(int argc, char **argv)
{
    const char *fmt = NULL;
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
        if (argv[start][1] == 'c')
        {
            /* -c FORMAT attached (-c%n) or separate (-c %n). */
            if (argv[start][2] != '\0')
                fmt = argv[start] + 2;
            else
            {
                if (start + 1 >= argc)
                {
                    sh_puts("stat: option requires an argument -- 'c'\n");
                    sh_puts("usage: stat [-c FORMAT] FILE...\n");
                    return 2;
                }
                fmt = argv[++start];
            }
            start++;
            continue;
        }
        return sh_unknown_opt("stat", argv[start][1]);
    }
    if (start >= argc)
    {
        sh_puts("usage: stat [-c FORMAT] FILE...\n");
        return 2;
    }
    int rc = 0;
    for (int i = start; i < argc; i++)
    {
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[i], resolved, sizeof(resolved));
        int idx = vfs_find(resolved);
        if (idx < 0)
        {
            /* /bin/<util>: a real executable file, stat'ed from the shared
             * multi-call image inode rather than from vfs_nodes[]. */
            const char *applet = vfs_bin_path(resolved);
            if (applet && vfs_bin_lookup(applet) >= 0)
            {
                if (fmt)
                {
                    sh_stat_print_fmt(fmt, argv[i], (unsigned long)VFS_BIN_IMAGE_BYTES, 0);
                    continue;
                }
                sh_puts("  File: ");
                sh_puts(argv[i]);
                sh_putc('\n');
                sh_puts("  Size: ");
                sh_print_ulong(VFS_BIN_IMAGE_BYTES);
                sh_puts(" bytes    Type: Regular File (rv64 ELF)\n");
                sh_puts(" Inode: ");
                sh_print_ulong((unsigned long)VFS_BIN_INODE);
                sh_puts("    Access: (0755/-rwxr-xr-x)\n");
                sh_puts(" Applet: multi-call image, initrd slot 1\n");
                continue;
            }
            sh_puts("stat: cannot stat '");
            sh_puts(argv[i]);
            sh_puts("': No such file or directory\n");
            rc = 1;
            continue;
        }
        vfs_node_t *n = &vfs_nodes[idx];
        if (fmt)
        {
            sh_stat_print_fmt(fmt, argv[i], (unsigned long)n->size, n->is_dir);
            continue;
        }
        sh_puts("  File: ");
        sh_puts(argv[i]);
        sh_putc('\n');
        sh_puts("  Size: ");
        sh_print_ulong(n->size);
        sh_puts(" bytes    Type: ");
        sh_puts(n->is_dir ? "Directory\n" : "Regular File\n");
        sh_puts(" Inode: ");
        sh_print_ulong((unsigned long)idx);
        sh_puts("    Access: ");
        sh_puts(n->is_dir ? "(0755/drwxr-xr-x)\n" : "(0644/-rw-r--r--)\n");
        sh_puts(" Modify: ");
        sh_print_ulong((unsigned long)n->mtime);
        sh_puts(" ticks\n");
    }
    return rc;
}

#endif /* SHELL_FILE_STAT_H */
