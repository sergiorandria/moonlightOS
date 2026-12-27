/*
 * shell_file.h - moonsh file-applet module (BusyBox style, Phase 1)
 *
 * Verbatim split of the file applets out of shell_core.h; no behavior change.
 * Ground truth for future flag/error work: BusyBox 1_36_stable applet help
 * text and per-applet sources (coreutils/ls.c, cat.c, head.c, tail.c, wc.c,
 * cp.c, mv.c, rm.c, mkdir.c, touch.c, stat.c, findutils/find.c, tee.c).
 *
 * Inclusion rule: included only by userspace/sh/shell_core.h, after the
 * engine primitives (sh_puts/sh_putc/sh_print_*, sh_stdin_data/len, sh_cwd)
 * and shell_expr.h are defined. Not a standalone translation unit.
 * All functions are static inline; the single shell_builtins[] table stays
 * in shell_core.h unchanged.
 */

#ifndef SHELL_FILE_H
#define SHELL_FILE_H

#include "../shell_binfs.h"
#include "../shell_vfs.h"

#include "shell_file_common.h"
#include "shell_file_ls.h"
#include "shell_file_cat.h"
#include "shell_file_fs.h"
#include "shell_file_mutate.h"
#include "shell_file_headtail.h"
#include "shell_file_wc.h"
#include "shell_file_stat.h"
#include "shell_file_find.h"
#include "shell_file_tee.h"

#endif /* SHELL_FILE_H */
