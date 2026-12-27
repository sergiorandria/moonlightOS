/*
 * shell_vfs.h - Embedded in-memory Virtual File System for moonsh
 *
 * Provides a lightweight, zero-allocation hierarchical VFS with:
 * - Directories and files in RAM
 * - Dynamic /proc virtual files (version, uptime, meminfo, cpuinfo, threads, mounts)
 * - Pre-populated system files (/etc/os-release, /etc/motd, /readme.txt, /bin/demo.sh)
 * - Canonical path resolution (., .., relative paths, cwd)
 */

#ifndef SHELL_VFS_H
#define SHELL_VFS_H

#include <stddef.h>
#include <stdint.h>

#include "shell_vfs_types.h"
#include "shell_vfs_path.h"
#include "shell_vfs_node.h"
#include "shell_vfs_proc.h"
#include "shell_vfs_init.h"

#endif /* SHELL_VFS_H */
