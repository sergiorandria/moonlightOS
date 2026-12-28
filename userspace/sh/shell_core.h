/*
 * shell_core.h - Production Minimal Shell Engine for moonsh (BusyBox style)
 *
 * Implements:
 * - 50+ built-in applets
 * - Embedded in-memory VFS with dynamic /proc filesystem
 * - Command sequence chaining (';'), pipes ('|'), output redirection ('>', '>>')
 * - Variable expansion ($?, $$, $USER, $HOSTNAME, $PWD, custom vars)
 * - Single/double quotes and escape sequence parsing
 * - Command history with expansion (!!, !n)
 * - Aliasing (alias, unalias)
 * - Expression evaluation (calc, expr, test, [)
 * - Zero dynamic heap allocation, fully freestanding rv64 & host compatible
 */

#ifndef SHELL_CORE_H
#define SHELL_CORE_H

#include "shell_binfs.h"
#include "shell_expr.h"
#include "shell_vfs.h"
#include <stddef.h>
#include <stdint.h>

#define SHELL_LINE_MAX 128
#define SHELL_ARGS_MAX 16
#define SHELL_HIST_MAX 8
#define SHELL_ENV_MAX 12
#define SHELL_ALIAS_MAX 12
#define SHELL_PIPE_MAX 1024

/* Weak kernel hooks for target builds */
__attribute__((weak)) int moonsh_kbd_status(char *buf, unsigned len);
__attribute__((weak)) void moonsh_system_reset(int do_reset);
/* Raw V2_INVOKE escape hatch (lib/moonlight.c moonlight_invoke, forwarded by
 * sh/shell_invoke.c). Weak for the same reason as the hooks around it: the
 * host-sim builds have no kernel, so `linux` reports that instead of linking
 * a symbol that cannot exist there. */
__attribute__((weak)) long moonsh_invoke(uint32_t op, long a1, long a2, long a3);
/* INVOKE sub-ops the shell issues by number (mirror kernel/kinternal.h;
 * shell_core.h stays includable without kernel headers). */
#define SH_INV_TIMEBASE 22u /* rdtime Hz */
#define SH_INV_RESPAWN 24u  /* reclaim + respawn supervised tid */
__attribute__((weak)) void moonsh_console_clear(void);
__attribute__((weak)) int moonsh_console_mode(void);
__attribute__((weak)) int moonsh_ps_line(char *buf, unsigned len, unsigned *cursor);
__attribute__((weak)) int moonsh_mem_status(char *buf, unsigned len);
__attribute__((weak)) int moonsh_dmesg(char *buf, unsigned len);
__attribute__((weak)) int moonsh_ipc_status(char *buf, unsigned len);
__attribute__((weak)) int moonsh_kill_tid(long tid, int op);
__attribute__((weak)) int moonsh_nice_tid(long tid, int prio);

/* Weak VFS legacy hooks (for backward compatibility) */
__attribute__((weak)) int vfs_create_legacy(unsigned caller, const char *name, unsigned cap,
                                            unsigned size, unsigned short color,
                                            unsigned short omode);
__attribute__((weak)) int vfs_open_legacy(unsigned caller, const char *name, unsigned rights);
__attribute__((weak)) int vfs_read_legacy(unsigned caller, int fd, void *buf, unsigned long len);
__attribute__((weak)) int vfs_write_legacy(unsigned caller, int fd, const void *buf,
                                           unsigned long len);
__attribute__((weak)) int vfs_close_legacy(unsigned caller, int fd);
__attribute__((weak)) int vfs_unlink_legacy(unsigned caller, const char *name);

/* External character output sink. Defined by host test or tty driver */
extern int moonlight_putc(char c);
extern int moonlight_yield(void);

/* Output redirection target */
typedef enum
{
    OUT_TTY = 0,
    OUT_BUFFER,
    OUT_VFS_FILE
} out_mode_t;

typedef struct
{
    out_mode_t mode;
    char *buf;
    int buf_pos;
    int buf_max;
    int vfs_fd;
    int append;
} shell_out_t;

static shell_out_t sh_out_active;
static char sh_pipe_buffer[SHELL_PIPE_MAX];
static char sh_pipe_buffer2[SHELL_PIPE_MAX];
static int sh_pipe_len = 0;
static const char *sh_stdin_data = NULL;
static int sh_stdin_pos = 0;
static int sh_stdin_len = 0;


#include "shell_io.h"
#include "shell_env.h"
#include "shell_cmds_basic.h"
#include "applets/shell_file.h"
#include "applets/shell_pkg.h"
#include "applets/shell_linux.h"
#include "shell_disk.h"
#include "shell_net.h"
#include "applets/shell_approve.h"
#include "shell_http.h"

#include "shell_cmds_tools.h"
#include "shell_filters.h"
#include "shell_cmds_env.h"
#include "shell_cmds_sys.h"

#include "shell_dispatch.h"
#include "shell_exec.h"

#endif /* SHELL_CORE_H */
