/*
 * shell_vfs_init.h - unlink and pre-populated filesystem setup.
 *
 * Verbatim split from shell_vfs.h; included only by shell_vfs.h in the
 * shell single-TU build. Not standalone: shares vfs_nodes[] and the
 * file-scope helpers defined in the earlier unity headers.
 */
#ifndef SHELL_VFS_INIT_H
#define SHELL_VFS_INIT_H

/* Delete a node (file or empty directory) */
static inline int vfs_unlink_node(const char *path)
{
    int idx = vfs_find(path);
    if (idx <= 0)
        return -1; /* root cannot be unlinked, not found */

    if (vfs_nodes[idx].is_dir)
    {
        /* Check if directory is empty */
        for (int i = 0; i < VFS_MAX_NODES; i++)
        {
            if (vfs_nodes[i].in_use && vfs_nodes[i].parent_idx == (uint16_t)idx)
            {
                return -2; /* not empty */
            }
        }
    }

    vfs_nodes[idx].in_use = 0;
    vfs_nodes[idx].name[0] = '\0';
    return 0;
}

/* Initialize VFS structure and pre-populate files */
static inline void vfs_init(void)
{
    if (vfs_initialized)
        return;

    for (int i = 0; i < VFS_MAX_NODES; i++)
    {
        vfs_nodes[i].in_use = 0;
    }

    /* Root / */
    vfs_nodes[0].in_use = 1;
    vfs_nodes[0].is_dir = 1;
    vfs_nodes[0].parent_idx = 0;
    vfs_nodes[0].size = 0;
    vfs_nodes[0].mtime = vfs_get_time();
    vfs_strcpy(vfs_nodes[0].name, "/", VFS_NAME_MAX);

    vfs_initialized = 1;

    /* Create standard directories */
    vfs_create_node("/etc", 1);
    vfs_create_node("/bin", 1); /* children come from the applet catalog */
    vfs_create_node("/proc", 1);
    vfs_create_node("/tmp", 1);
    vfs_create_node("/dev", 1);

    /* /etc/os-release */
    int fd = vfs_create_node("/etc/os-release", 0);
    if (fd >= 0)
    {
        const char *os_rel = "NAME=\"MoonlightOS\"\n"
                             "VERSION=\"0.3.0\"\n"
                             "ID=\"moonlight\"\n"
                             "PRETTY_NAME=\"MoonlightOS 0.3.0 (RISC-V Sv39 Microkernel)\"\n"
                             "ARCH=\"riscv64\"\n"
                             "HOME_URL=\"https://github.com/sergiorandria/moonlightOS\"\n";
        vfs_write_file(fd, os_rel, vfs_strlen(os_rel), 0);
    }

    /* /etc/motd */
    fd = vfs_create_node("/etc/motd", 0);
    if (fd >= 0)
    {
        const char *motd = "==========================================================\n"
                           "  MoonlightOS 0.3 - Production Microkernel Shell (moonsh) \n"
                           "  Built with pure inline IPC & unified BusyBox applets   \n"
                           "==========================================================\n"
                           "Type 'help' or 'busybox' to list available commands.\n";
        vfs_write_file(fd, motd, vfs_strlen(motd), 0);
    }

    /* /etc/version */
    fd = vfs_create_node("/etc/version", 0);
    if (fd >= 0)
    {
        const char *ver = "0.3.0\n";
        vfs_write_file(fd, ver, vfs_strlen(ver), 0);
    }

    /* /etc/hostname */
    fd = vfs_create_node("/etc/hostname", 0);
    if (fd >= 0)
    {
        const char *host = "moonlight\n";
        vfs_write_file(fd, host, vfs_strlen(host), 0);
    }

    /* /readme.txt */
    fd = vfs_create_node("/readme.txt", 0);
    if (fd >= 0)
    {
        const char *readme = "MoonlightOS Production Shell (moonsh)\n"
                             "-------------------------------------\n"
                             "Features:\n"
                             "  - In-memory VFS with dynamic /proc filesystem\n"
                             "  - Command chaining (';'), pipes ('|'), and output redirection ('>', '>>')\n"
                             "  - Variable expansion ($?, $$, $USER, $HOSTNAME, $PWD)\n"
                             "  - Built-in arithmetic evaluator ('calc' / 'expr')\n"
                             "  - Over 50 BusyBox-compatible commands\n";
        vfs_write_file(fd, readme, vfs_strlen(readme), 0);
    }

    /* /bin/demo.sh */
    fd = vfs_create_node("/bin/demo.sh", 0);
    if (fd >= 0)
    {
        const char *demo = "# MoonlightOS demonstration script\n"
                           "echo \"[+] System architecture:\"\n"
                           "uname -a\n"
                           "echo \"[+] System uptime:\"\n"
                           "uptime\n"
                           "echo \"[+] Process list:\"\n"
                           "ps\n"
                           "echo \"[+] Finished demo.\"\n";
        vfs_write_file(fd, demo, vfs_strlen(demo), 0);
    }

    /* /repo: the package repo (`pkg avail` / `pkg install`). One .pkg file
     * per package; a package payload can add commands under /pkg/bin. */
    vfs_create_node("/repo", 1);
    fd = vfs_create_node("/repo/hello.pkg", 0);
    if (fd >= 0)
    {
        const char *pkg = "NAME hello\n"
                          "VERSION 1.0\n"
                          "DESC greet from an installed package\n"
                          "FILE /pkg/bin/hello\n"
                          "echo hello from the hello package\n"
                          "FILE /pkg/share/hello.txt\n"
                          "installed by pkg 1.0\n";
        vfs_write_file(fd, pkg, vfs_strlen(pkg), 0);
    }

    /* Register virtual files inside /proc */
    vfs_create_node("/proc/version", 0);
    vfs_create_node("/proc/uptime", 0);
    vfs_create_node("/proc/meminfo", 0);
    vfs_create_node("/proc/cpuinfo", 0);
    vfs_create_node("/proc/threads", 0);
    vfs_create_node("/proc/mounts", 0);
}

#endif /* SHELL_VFS_INIT_H */
