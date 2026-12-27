/*
 * shell_vfs_node.h - lookup, slot allocation, node creation and file writes.
 *
 * Verbatim split from shell_vfs.h; included only by shell_vfs.h in the
 * shell single-TU build. Not standalone: shares vfs_nodes[] and the
 * file-scope helpers defined in the earlier unity headers.
 */
#ifndef SHELL_VFS_NODE_H
#define SHELL_VFS_NODE_H

/* Find node index by path */
static inline int vfs_find(const char *path)
{
    if (!vfs_initialized || !path)
        return -1;
    if (vfs_strcmp(path, "/") == 0)
        return 0; /* root */

    /* Normalize path */
    char norm[VFS_PATH_MAX];
    vfs_resolve_path("/", path, norm, sizeof(norm));

    /* Walk path components */
    int cur_idx = 0;
    const char *p = norm;
    while (*p == '/')
        p++;

    while (*p)
    {
        char seg[VFS_NAME_MAX];
        int l = 0;
        while (*p && *p != '/' && l < VFS_NAME_MAX - 1)
        {
            seg[l++] = *p++;
        }
        seg[l] = '\0';
        while (*p == '/')
            p++;

        int found = -1;
        for (int i = 0; i < VFS_MAX_NODES; i++)
        {
            if (vfs_nodes[i].in_use && vfs_nodes[i].parent_idx == (uint16_t)cur_idx &&
                vfs_strcmp(vfs_nodes[i].name, seg) == 0)
            {
                found = i;
                break;
            }
        }
        if (found < 0)
            return -1;
        cur_idx = found;
    }
    return cur_idx;
}

/* Allocate a new node */
static inline int vfs_alloc_node(int parent_idx, const char *name, uint8_t is_dir)
{
    for (int i = 0; i < VFS_MAX_NODES; i++)
    {
        if (!vfs_nodes[i].in_use)
        {
            vfs_nodes[i].in_use = 1;
            vfs_nodes[i].is_dir = is_dir;
            vfs_nodes[i].parent_idx = (uint16_t)parent_idx;
            vfs_nodes[i].size = 0;
            vfs_nodes[i].mtime = vfs_get_time();
            vfs_nodes[i].data[0] = '\0';
            vfs_strcpy(vfs_nodes[i].name, name, VFS_NAME_MAX);
            return i;
        }
    }
    return -1;
}

/* Create a file or directory at path */
static inline int vfs_create_node(const char *path, uint8_t is_dir)
{
    char norm[VFS_PATH_MAX];
    vfs_resolve_path("/", path, norm, sizeof(norm));

    if (vfs_strcmp(norm, "/") == 0)
        return 0;
    if (vfs_find(norm) >= 0)
        return -1; /* already exists */

    /* Find parent directory */
    char parent_path[VFS_PATH_MAX];
    char child_name[VFS_NAME_MAX];
    int len = vfs_strlen(norm);
    int last_slash = -1;
    for (int i = len - 1; i >= 0; i--)
    {
        if (norm[i] == '/')
        {
            last_slash = i;
            break;
        }
    }
    if (last_slash <= 0)
    {
        vfs_strcpy(parent_path, "/", sizeof(parent_path));
        vfs_strcpy(child_name, norm + 1, sizeof(child_name));
    }
    else
    {
        int i;
        for (i = 0; i < last_slash; i++)
            parent_path[i] = norm[i];
        parent_path[i] = '\0';
        vfs_strcpy(child_name, norm + last_slash + 1, sizeof(child_name));
    }

    int pidx = vfs_find(parent_path);
    if (pidx < 0 || !vfs_nodes[pidx].is_dir)
        return -2; /* parent not found or not dir */

    return vfs_alloc_node(pidx, child_name, is_dir);
}

/* Write content to a file node */
static inline int vfs_write_file(int idx, const char *buf, int len, int append)
{
    if (idx < 0 || idx >= VFS_MAX_NODES || !vfs_nodes[idx].in_use || vfs_nodes[idx].is_dir)
        return -1;

    vfs_node_t *node = &vfs_nodes[idx];
    int start_pos = append ? (int)node->size : 0;
    int write_len = len;

    if (start_pos + write_len >= VFS_FILE_MAX)
    {
        write_len = VFS_FILE_MAX - 1 - start_pos;
        if (write_len < 0)
            write_len = 0;
    }

    for (int i = 0; i < write_len; i++)
    {
        node->data[start_pos + i] = buf[i];
    }
    node->size = (uint32_t)(start_pos + write_len);
    node->data[node->size] = '\0';
    node->mtime = vfs_get_time();
    return write_len;
}

#endif /* SHELL_VFS_NODE_H */
