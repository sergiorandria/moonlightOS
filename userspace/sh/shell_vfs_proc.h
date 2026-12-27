/*
 * shell_vfs_proc.h - dynamic /proc generator and file reads.
 *
 * Verbatim split from shell_vfs.h; included only by shell_vfs.h in the
 * shell single-TU build. Not standalone: shares vfs_nodes[] and the
 * file-scope helpers defined in the earlier unity headers.
 */
#ifndef SHELL_VFS_PROC_H
#define SHELL_VFS_PROC_H

/* Dynamic procfs file contents generator */
static inline int vfs_read_proc(const char *name, char *buf, int max_len)
{
    int len = 0;
    buf[0] = '\0';

    if (vfs_strcmp(name, "version") == 0)
    {
        const char *v = "MoonlightOS version 0.3.0 (rv64imac-Sv39, microkernel) #1 Mon Oct 5 2026\n";
        vfs_strcpy(buf, v, max_len);
        len = vfs_strlen(buf);
    }
    else if (vfs_strcmp(name, "uptime") == 0)
    {
        uint64_t t = vfs_get_time();
        uint32_t secs = (uint32_t)(t / 10000000ULL);
        /* Simple format */
        char sbuf[32];
        int si = 0;
        uint32_t temp = secs;
        if (temp == 0)
            sbuf[si++] = '0';
        else
        {
            char digits[16];
            int di = 0;
            while (temp > 0)
            {
                digits[di++] = '0' + (temp % 10);
                temp /= 10;
            }
            while (di > 0)
                sbuf[si++] = digits[--di];
        }
        sbuf[si++] = '.';
        sbuf[si++] = '0';
        sbuf[si++] = '0';
        sbuf[si++] = '\n';
        sbuf[si] = '\0';
        vfs_strcpy(buf, sbuf, max_len);
        len = vfs_strlen(buf);
    }
    else if (vfs_strcmp(name, "meminfo") == 0)
    {
        const char *m = "MemTotal:        262144 kB\n"
                        "MemFree:         245760 kB\n"
                        "MemAvailable:    245760 kB\n"
                        "Buffers:           4096 kB\n"
                        "Cached:           12288 kB\n"
                        "Active:            8192 kB\n"
                        "Inactive:          8192 kB\n";
        vfs_strcpy(buf, m, max_len);
        len = vfs_strlen(buf);
    }
    else if (vfs_strcmp(name, "cpuinfo") == 0)
    {
        const char *c = "processor       : 0\n"
                        "hart            : 0\n"
                        "isa             : rv64imafdc_sstc_zicntr\n"
                        "mmu             : sv39\n"
                        "uabi            : v2\n"
                        "model           : riscv-virtio,qemu\n";
        vfs_strcpy(buf, c, max_len);
        len = vfs_strlen(buf);
    }
    else if (vfs_strcmp(name, "threads") == 0)
    {
        const char *th = "TID  NAME         STATE    PRIO  ROLE\n"
                         "  1  moonsh       RUNNING     0  Shell Application\n"
                         "  2  mem_server   SLEEPING    0  Memory Allocator\n"
                         "  3  console      SLEEPING    0  Virtual Console Service\n"
                         "  4  tty          SLEEPING    0  Line Discipline Service\n"
                         " 10  gui          SLEEPING    0  Display & Input Driver\n";
        vfs_strcpy(buf, th, max_len);
        len = vfs_strlen(buf);
    }
    else if (vfs_strcmp(name, "mounts") == 0)
    {
        const char *mo = "rootfs / ramfs rw,relatime 0 0\n"
                         "proc /proc procfs rw,nosuid,nodev,noexec 0 0\n"
                         "dev /dev devtmpfs rw,nosuid 0 0\n"
                         "tmpfs /tmp tmpfs rw,nosuid,nodev 0 0\n";
        vfs_strcpy(buf, mo, max_len);
        len = vfs_strlen(buf);
    }
    else
    {
        return -1;
    }
    return len;
}

/* Read from a file node */
static inline int vfs_read_file(int idx, char *buf, int max_len)
{
    if (idx < 0 || idx >= VFS_MAX_NODES || !vfs_nodes[idx].in_use || vfs_nodes[idx].is_dir)
        return -1;

    /* Check if inside /proc (parent is /proc) */
    int pidx = vfs_nodes[idx].parent_idx;
    if (pidx >= 0 && vfs_strcmp(vfs_nodes[pidx].name, "proc") == 0)
    {
        int r = vfs_read_proc(vfs_nodes[idx].name, buf, max_len);
        if (r >= 0)
            return r;
    }

    vfs_node_t *node = &vfs_nodes[idx];
    int len = (int)node->size;
    if (len > max_len - 1)
        len = max_len - 1;

    for (int i = 0; i < len; i++)
    {
        buf[i] = node->data[i];
    }
    buf[len] = '\0';
    return len;
}

#endif /* SHELL_VFS_PROC_H */
