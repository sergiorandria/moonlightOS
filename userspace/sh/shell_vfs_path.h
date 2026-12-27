/*
 * shell_vfs_path.h - canonical path resolution and /bin directory detection.
 *
 * Verbatim split from shell_vfs.h; included only by shell_vfs.h in the
 * shell single-TU build. Not standalone: shares vfs_nodes[] and the
 * file-scope helpers defined in the earlier unity headers.
 */
#ifndef SHELL_VFS_PATH_H
#define SHELL_VFS_PATH_H

/* Path canonicalization: combines cwd and rel_path into canonical absolute path */
static inline void vfs_resolve_path(const char *cwd, const char *rel, char *out, int max_len)
{
    char temp[VFS_PATH_MAX];

    if (!rel || rel[0] == '\0')
    {
        vfs_strcpy(out, cwd ? cwd : "/", max_len);
        return;
    }

    if (rel[0] == '/')
    {
        vfs_strcpy(temp, rel, sizeof(temp));
    }
    else
    {
        vfs_strcpy(temp, cwd ? cwd : "/", sizeof(temp));
        if (temp[vfs_strlen(temp) - 1] != '/')
        {
            vfs_strcat(temp, "/", sizeof(temp));
        }
        vfs_strcat(temp, rel, sizeof(temp));
    }

    /* Tokenize segments by '/' and resolve . and .. */
    char segs[16][VFS_NAME_MAX];
    int nsegs = 0;
    const char *p = temp;

    while (*p)
    {
        while (*p == '/')
            p++;
        if (!*p)
            break;
        int l = 0;
        char seg[VFS_NAME_MAX];
        while (*p && *p != '/' && l < VFS_NAME_MAX - 1)
        {
            seg[l++] = *p++;
        }
        seg[l] = '\0';

        if (vfs_strcmp(seg, ".") == 0)
        {
            /* ignore */
        }
        else if (vfs_strcmp(seg, "..") == 0)
        {
            if (nsegs > 0)
                nsegs--;
        }
        else
        {
            if (nsegs < 16)
            {
                vfs_strcpy(segs[nsegs++], seg, VFS_NAME_MAX);
            }
        }
    }

    if (nsegs == 0)
    {
        vfs_strcpy(out, "/", max_len);
        return;
    }

    out[0] = '\0';
    for (int i = 0; i < nsegs; i++)
    {
        vfs_strcat(out, "/", max_len);
        vfs_strcat(out, segs[i], max_len);
    }
}

/* Is this node the /bin directory? Its children are not in vfs_nodes[]: they
 * are the applet catalog in shell_binfs.h, so readdir has to append them.
 *
 * Detected structurally (root child named "bin") on purpose. vfs_node_t is
 * also the on-disk image format: `sync` writes the array verbatim and
 * `mount` copies it back, so a marker field would be a format change that a
 * restored image silently resets to zero. A name test cannot be clobbered
 * by a restore, and /bin is created by vfs_init before any other root child
 * can take the name. */
static inline int vfs_is_bin_dir(int idx)
{
    return idx > 0 && idx < VFS_MAX_NODES && vfs_nodes[idx].in_use &&
           vfs_nodes[idx].is_dir && vfs_nodes[idx].parent_idx == 0 &&
           vfs_strcmp(vfs_nodes[idx].name, "bin") == 0;
}

#endif /* SHELL_VFS_PATH_H */
