/*
 * shell_dispatch.h - builtin dispatch table and single-command execution.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_DISPATCH_H
#define SHELL_DISPATCH_H

/* ============================================================================
 * Command Dispatch Table
 *
 * Single source of truth for dispatch, `help`, and `which`.  `syn` is the
 * one-line help printed by `help <cmd>`; rows with show == 0 are aliases of
 * the preceding primary and are kept out of the `help` listing.
 * ============================================================================ */

#define SH_HELP_HELP "[cmd]  list builtins, or describe one (busybox too)"
#define SH_HELP_ECHO "[-n] [-e] <text>  print text (+ newline unless -n)"
#define SH_HELP_HEX "<text>|file  hexdump bytes"
#define SH_HELP_CRC "<file>|text  compute IEEE CRC-32"
#define SH_HELP_CALC "<expr>  integer arithmetic (+ - * / % & | ^ << >>)"
#define SH_HELP_TEST "<cond>  test (-z -n = != -eq -f -d)"
#define SH_HELP_EXPORT "[name=value]  show or set environment variables"
#define SH_HELP_SOURCE "<file>  execute a shell script"
#define SH_HELP_PKG "<cmd> [name]  package manager (list/avail/info/install/remove/files)"
#define SH_HELP_LINUX "run a Linux program (native musl binary, initrd slot 11)"
#define SH_HELP_APPROVE "<idx> <hash>  approve a qrexec ask (AdminVM forwards to broker)"
#define SH_HELP_DENY "<idx> <hash>  deny a qrexec ask"
#define SH_HELP_WHICH "<cmd>  identify a command (builtin / alias / not found)"
#define SH_HELP_CLEAR "clear the screen (cls too)"
#define SH_HELP_UPTIME "time since boot (ticks too)"
#define SH_HELP_VER "OS version (uname too)"
#define SH_HELP_MEM "allocator + page-table usage (free too)"
#define SH_HELP_EXIT "[code]  leave the shell"

/* Defined after the table it dispatches into (see cmd_busybox below). */
static inline int cmd_busybox(int argc, char **argv);

static const builtin_cmd_t shell_builtins[] = {
    {"help", cmd_help, SH_HELP_HELP, 1},
    {"?", cmd_help, SH_HELP_HELP, 0},
    {"busybox", cmd_busybox, "[applet [args]]  run a /bin applet, or list them all", 0},
    {"echo", cmd_echo, SH_HELP_ECHO, 1},
    {"printf", cmd_printf, "<fmt> [args...]  formatted print (%s %d %u %x %c %%)", 1},
    {"pwd", cmd_pwd, "print working directory", 1},
    {"cd", cmd_cd, "[dir]  change directory (no arg: /)", 1},
    {"ls", cmd_ls, "[-lart] [-A] [-h] [-R] [-d] [-1] [-F] [-p] [-S] [dir]  list files", 1},
    {"cat", cmd_cat, "[-n] <file>...  print file contents", 1},
    {"touch", cmd_touch, "<file>...  create or update file", 1},
    {"write", cmd_write, "[-a] [-x] <file> <text...>  write a file (append / hex bytes)", 1},
    {"rm", cmd_rm, "[-f] [-r] <file>  delete own closed file", 1},
    {"cp", cmd_cp, "<src> <dst>  copy file", 1},
    {"mv", cmd_mv, "<src> <dst>  move / rename file", 1},
    {"mkdir", cmd_mkdir, "[-p] <dir>  create directory", 1},
    {"rmdir", cmd_rmdir, "<dir>  remove empty directory", 1},
    {"head", cmd_head, "[-n N]  print first N lines", 1},
    {"tail", cmd_tail, "[-n N]  print last N lines", 1},
    {"wc", cmd_wc, "[-l -w -c]  word, line, char count", 1},
    {"grep", cmd_grep, "[-i -n -v] <pattern> [file]  search text", 1},
    {"stat", cmd_stat, "<file>  file status and metadata", 1},
    {"sync", cmd_sync, "commit the filesystem to the sealed disk", 1},
    {"mount", cmd_mount, "restore the filesystem from the sealed disk", 1},
    {"net", cmd_net, "show the network address (ip/gw/dns)", 1},
    {"ping", cmd_ping, "<a.b.c.d>  one ICMP echo via the net service", 1},
    {"wget", cmd_wget, "[-o <file>] <a.b.c.d> [port] [path]  HTTP GET; -o stores the body in the VFS", 1},
    {"find", cmd_find, "[path]  find files", 1},
    {"tee", cmd_tee, "[-a] <file>  replicate input to stdout & file", 1},
    {"hex", cmd_hex, SH_HELP_HEX, 1},
    {"hd", cmd_hex, SH_HELP_HEX, 0},
    {"hexdump", cmd_hex, SH_HELP_HEX, 0},
    {"xxd", cmd_hex, SH_HELP_HEX, 0},
    {"base64", cmd_base64, "[-d] [string|file]  encode or decode Base64", 1},
    {"crc32", cmd_crc32, SH_HELP_CRC, 1},
    {"sum", cmd_crc32, SH_HELP_CRC, 0},
    {"calc", cmd_calc, SH_HELP_CALC, 1},
    {"expr", cmd_calc, SH_HELP_CALC, 0},
    {"sort", cmd_sort, "[-r] [-n] [-u] [file]  sort lines", 1},
    {"uniq", cmd_uniq, "[-c] [-d] [-u] [file]  filter adjacent duplicate lines", 1},
    {"strings", cmd_strings, "[-n N] [file]  print printable strings (default 4)", 1},
    {"seq", cmd_seq, "[first] [incr] last  print a sequence of numbers", 1},
    {"yes", cmd_yes, "[str]  output a string repeatedly", 1},
    {"rand", cmd_rand, "[min max]  pseudo-random number", 1},
    {"banner", cmd_banner, "<text>  render a 5x5 ASCII banner", 1},
    {"test", cmd_test, SH_HELP_TEST, 1},
    {"[", cmd_test, SH_HELP_TEST, 0},
    {"true", cmd_true, "return 0", 1},
    {"false", cmd_false, "return 1", 1},
    {"export", cmd_export, SH_HELP_EXPORT, 1},
    {"env", cmd_export, SH_HELP_EXPORT, 0},
    {"set", cmd_export, SH_HELP_EXPORT, 0},
    {"unset", cmd_unset, "<var>  unset environment variable", 1},
    {"pkg", cmd_pkg, SH_HELP_PKG, 1},
    {"linux", cmd_linux, SH_HELP_LINUX, 1},
    {"approve", cmd_approve, SH_HELP_APPROVE, 1},
    {"deny", cmd_deny, SH_HELP_DENY, 1},
    {"source", cmd_source, SH_HELP_SOURCE, 1},
    {".", cmd_source, SH_HELP_SOURCE, 0},
    {"alias", cmd_alias, "[name=value]  define or list aliases", 1},
    {"unalias", cmd_unalias, "<name>  remove an alias", 1},
    {"which", cmd_which, SH_HELP_WHICH, 1},
    {"type", cmd_which, SH_HELP_WHICH, 0},
    {"history", cmd_history, "list recent commands (!! / !n repeat)", 1},
    {"clear", cmd_clear, SH_HELP_CLEAR, 1},
    {"cls", cmd_clear, SH_HELP_CLEAR, 0},
    {"console", cmd_console, "show serial/VGA routing (split vs mirror)", 1},
    {"yield", cmd_yield, "yield the CPU (ecall test)", 1},
    {"sleep", cmd_sleep, "<ticks>  wait N 100ms timer ticks", 1},
    {"uptime", cmd_uptime, SH_HELP_UPTIME, 1},
    {"ticks", cmd_uptime, SH_HELP_UPTIME, 0},
    {"date", cmd_uptime, SH_HELP_UPTIME, 0},
    {"time", cmd_uptime, SH_HELP_UPTIME, 0},
    {"ver", cmd_uname, SH_HELP_VER, 1},
    {"version", cmd_uname, SH_HELP_VER, 0},
    {"uname", cmd_uname, "[-a -s -r -m]  system information", 0},
    {"kbd", cmd_kbd, "keyboard driver status", 1},
    {"ps", cmd_ps, "threads + next pick (cooperative dispatch)", 1},
    {"kill", cmd_kill, "[-STOP|-CONT] <tid>  destroy | suspend | resume", 1},
    {"sigtest", cmd_sigtest, "kernel native signal syscalls (kill/sigpending/dequeue)", 1},
    {"nice", cmd_nice, "<tid> <prio>  retarget priority 0-255 (0 highest)", 1},
    {"mem", cmd_mem, SH_HELP_MEM, 1},
    {"free", cmd_mem, SH_HELP_MEM, 0},
    {"ipc", cmd_ipc, "IPC subsystem table and status", 1},
    {"dmesg", cmd_dmesg, "display kernel boot messages", 1},
    {"respawn", cmd_respawn, "<tid>  restart a supervised service", 1},
    {"poweroff", cmd_poweroff, "halt the machine (SBI SRST)", 1},
    {"reboot", cmd_reboot, "reset the machine (SBI SRST)", 1},
    {"exit", cmd_exit, SH_HELP_EXIT, 1},
    {"quit", cmd_exit, SH_HELP_EXIT, 0},
    {NULL, NULL, NULL, 0}};

/* Populate /bin from the builtin table: one file per utility, all hard
 * links to the multi-call image (shell_binfs.h). Deriving the catalog from
 * shell_builtins[] is the point - there is no second list to keep in step,
 * so a new builtin becomes a new /bin file on the next call and `ls /bin`
 * can never disagree with `help`. Idempotent and cheap after the first call
 * (vfs_bin_register de-duplicates by name). Names that are not filenames are
 * skipped: the POSIX `.` shorthand has no /bin file on Linux either, so
 * `vfs_bin_register` refuses it and `which .` reports the builtin path only
 * as a courtesy. */
static int shell_bin_synced;

static inline void shell_bin_sync(void)
{
    if (shell_bin_synced)
        return;
    for (int i = 0; shell_builtins[i].name != NULL; i++)
        vfs_bin_register(shell_builtins[i].name);
    shell_bin_synced = 1;
}

/* busybox [applet [args...]] - the multi-call entry point, as on Linux.
 * No argument lists /bin (the same names, one per column); with an applet
 * it runs that applet with argv shifted so the applet still sees its own
 * name at argv[0] and its arguments after it. */
static inline int cmd_busybox(int argc, char **argv)
{
    shell_bin_sync();
    if (argc < 2)
    {
        sh_puts("BusyBox multi-call applets in /bin (");
        sh_print_ulong((unsigned long)vfs_bin_count());
        sh_puts(" files, one inode):\n");
        int col = 0;
        for (int i = 0; i < vfs_bin_count(); i++)
        {
            const char *n = vfs_bin_name(i);
            if (!n)
                continue;
            sh_puts(n);
            for (int k = vfs_strlen(n); k < 16; k++)
                sh_putc(' ');
            if (++col % 4 == 0)
                sh_putc('\n');
        }
        if (col % 4 != 0)
            sh_putc('\n');
        sh_puts("usage: busybox <applet> [args...]    or    /bin/<applet> [args...]\n");
        return 0;
    }
    const builtin_cmd_t *b = sh_find_builtin(argv[1]);
    if (!b)
    {
        sh_puts("busybox: applet not found: ");
        sh_puts(argv[1]);
        sh_putc('\n');
        return 127;
    }
    return b->func(argc - 1, argv + 1);
}

/* Single command execution */
static inline int shell_exec_single_cmd(char *cmd_line)
{
    /* Skip leading whitespace */
    while (*cmd_line == ' ' || *cmd_line == '\t')
        cmd_line++;
    if (*cmd_line == '\0' || *cmd_line == '#')
        return 0;

    /* Check for output redirection (> or >>) */
    char *redir_target = NULL;
    int append = 0;
    char *p = cmd_line;

    while (*p)
    {
        if (*p == '>')
        {
            *p = '\0';
            p++;
            if (*p == '>')
            {
                append = 1;
                p++;
            }
            while (*p == ' ' || *p == '\t')
                p++;
            redir_target = p;
            /* strip trailing whitespace from target */
            char *te = redir_target;
            while (*te && *te != ' ' && *te != '\t')
                te++;
            *te = '\0';
            break;
        }
        p++;
    }

    /* Tokenize command */
    char *argv[SHELL_ARGS_MAX];
    int argc = sh_tokenize(cmd_line, argv, SHELL_ARGS_MAX);
    if (argc == 0)
        return 0;

    /* Check for alias replacement on first argument */
    const char *aliased = sh_get_alias(argv[0]);
    if (aliased)
    {
        char expanded[SHELL_LINE_MAX];
        vfs_strcpy(expanded, aliased, sizeof(expanded));
        for (int i = 1; i < argc; i++)
        {
            vfs_strcat(expanded, " ", sizeof(expanded));
            vfs_strcat(expanded, argv[i], sizeof(expanded));
        }
        return shell_exec_single_cmd(expanded);
    }

    /* Setup redirection if requested. Save/restore only when active:
     * an unconditional restore would clobber pipe-capture buf_pos
     * (stage-1 writes share sh_out_active, entry copy has buf_pos=0). */
    shell_out_t old_out;
    int did_redir = 0;
    int redir_fd = -1;
    if (redir_target && *redir_target)
    {
        old_out = sh_out_active;
        did_redir = 1;
        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, redir_target, resolved, sizeof(resolved));
        redir_fd = vfs_find(resolved);
        if (redir_fd < 0)
        {
            redir_fd = vfs_create_node(resolved, 0);
        }
        if (redir_fd >= 0)
        {
            if (!append)
                vfs_nodes[redir_fd].size = 0;
            sh_out_active.mode = OUT_VFS_FILE;
            sh_out_active.vfs_fd = redir_fd;
            sh_out_active.append = append;
        }
    }

    /* Linux-style resolution: a utility is a file, so `/bin/ls`, `./ls` and
     * `ls` name the same applet. Canonicalize the operand and, when it
     * spells a /bin child, look the applet up by its file name. argv is
     * left untouched, so the applet still sees how it was invoked.
     *
     * cmd_path lives at function scope on purpose: vfs_bin_path() returns a
     * pointer INTO its argument (the name after "/bin/"), not a copy, so
     * cmd_name aliases this buffer for the rest of the function. Holding it
     * in a nested block left cmd_name dangling at the builtin loop below - an
     * ASan stack-use-after-scope, and in a real frame a name overwritten by
     * whatever reused the stack slot. */
    char cmd_path[VFS_PATH_MAX];
    const char *cmd_name = argv[0];
    {
        vfs_resolve_path(sh_cwd, argv[0], cmd_path, sizeof(cmd_path));
        const char *applet = vfs_bin_path(cmd_path);
        if (applet)
            cmd_name = applet;
    }

    int status = 127;
    for (int i = 0; shell_builtins[i].name != NULL; i++)
    {
        if (vfs_strcmp(shell_builtins[i].name, cmd_name) == 0)
        {
            status = shell_builtins[i].func(argc, argv);
            break;
        }
    }

    /* Not a builtin: an installed package command (/pkg/bin/<name>, a script
     * placed by `pkg install`) runs next. */
    if (status == 127)
    {
        int rc = pkg_run(cmd_name);
        if (rc >= 0)
            status = rc;
    }

    if (status == 127)
    {
        sh_puts("moonsh: unknown command: ");
        sh_puts(argv[0]);
        sh_puts("\nType 'help' for available commands\n");
    }

    /* Restore output (only if redirected) */
    if (did_redir)
        sh_out_active = old_out;
    sh_last_status = status;
    return status;
}

#endif /* SHELL_DISPATCH_H */
