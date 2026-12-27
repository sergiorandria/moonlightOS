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

#include "shell_pkg_text.h"
#include "shell_pkg_db.h"
#include "shell_pkg_repo.h"
#include "shell_pkg_install.h"
#include "shell_pkg_cmds.h"
#include "shell_pkg_run.h"

#endif /* SHELL_PKG_H */
