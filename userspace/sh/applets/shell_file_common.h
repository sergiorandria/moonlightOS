/*
 * shell_file_common.h - shared applet error and unknown-option helpers.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_COMMON_H
#define SHELL_FILE_COMMON_H

/*
 * Task 2 compat helpers (BusyBox 1_36_stable).
 *
 * Error pattern mimics libbb/bb_simple_perror_msg(): applet-prefixed
 * messages through the single sh_puts sink (no stderr split yet).
 * Exit codes: 0 success, 1 runtime/partial failure, 2 usage error;
 * $? reflects them via sh_last_status. Verbs below are the BusyBox
 * coreutils texts (spec Sec 4); ramfs has no errno, so the trailing
 * reason is a fixed string chosen by the caller.
 *
 * Prints: "<prog>: <verb> '<path>': <msg>" (cat-style applets with no
 * verb print "<prog>: <path>: <msg>").
 */
static inline void sh_file_error(const char *prog, const char *path, const char *msg)
{
    const char *verb = NULL;
    if (prog)
    {
        if (vfs_strcmp(prog, "ls") == 0)
            verb = "cannot access";
        else if (vfs_strcmp(prog, "cp") == 0)
            verb = "cannot stat";
        else if (vfs_strcmp(prog, "mv") == 0)
            verb = "can't rename";
        else if (vfs_strcmp(prog, "rm") == 0)
            verb = "cannot remove";
        else if (vfs_strcmp(prog, "mkdir") == 0)
            verb = "can't create directory";
        /* cat + unknown progs: no verb ("cat: <path>: <msg>"). */
    }
    sh_puts(prog ? prog : "?");
    sh_puts(": ");
    if (verb)
    {
        sh_puts(verb);
        sh_puts(" '");
        sh_puts(path ? path : "?");
        sh_puts("': ");
    }
    else
    {
        sh_puts(path ? path : "?");
        sh_puts(": ");
    }
    sh_puts(msg ? msg : "");
    sh_putc('\n');
}

/*
 * BusyBox getopt32-style unknown-option path: "<prog>: invalid option --
 * 'x'" + usage line, returning 2 (usage error). Usage strings match each
 * applet's own usage text.
 */
static inline int sh_unknown_opt(const char *prog, char opt)
{
    sh_puts(prog ? prog : "?");
    sh_puts(": invalid option -- '");
    sh_putc(opt);
    sh_puts("'\n");
    if (!prog)
    {
        sh_puts("usage: ? [ARGS]...\n");
    }
    else if (vfs_strcmp(prog, "ls") == 0)
    {
        sh_puts("usage: ls [-1AaCdFhlpRx] [FILE]...\n");
    }
    else if (vfs_strcmp(prog, "cat") == 0)
    {
        sh_puts("usage: cat [-bnEs] [FILE]...\n");
    }
    else if (vfs_strcmp(prog, "touch") == 0)
    {
        sh_puts("usage: touch [-c] FILE...\n");
    }
    else if (vfs_strcmp(prog, "write") == 0)
    {
        sh_puts("usage: write <file> <text...>\n");
    }
    else if (vfs_strcmp(prog, "rm") == 0)
    {
        sh_puts("usage: rm [-fiRr] FILE...\n");
    }
    else if (vfs_strcmp(prog, "cp") == 0)
    {
        sh_puts("usage: cp [-fiRr] SOURCE... DEST\n");
    }
    else if (vfs_strcmp(prog, "mv") == 0)
    {
        sh_puts("usage: mv [-fi] SOURCE... DEST\n");
    }
    else if (vfs_strcmp(prog, "mkdir") == 0)
    {
        sh_puts("usage: mkdir [-p] <dir...>\n");
    }
    else if (vfs_strcmp(prog, "rmdir") == 0)
    {
        sh_puts("usage: rmdir [-p] DIR...\n");
    }
    else if (vfs_strcmp(prog, "head") == 0)
    {
        sh_puts("usage: head [-n N] [-c N] [-qv] [FILE]...\n");
    }
    else if (vfs_strcmp(prog, "tail") == 0)
    {
        sh_puts("usage: tail [-n N] [-c N] [-qv] [FILE]...\n");
    }
    else if (vfs_strcmp(prog, "wc") == 0)
    {
        sh_puts("usage: wc [-lwcmL] [FILE]...\n");
    }
    else if (vfs_strcmp(prog, "stat") == 0)
    {
        sh_puts("usage: stat [-c FORMAT] FILE...\n");
    }
    else if (vfs_strcmp(prog, "find") == 0)
    {
        sh_puts("usage: find [PATH] [-name PAT] [-type f|d] [-maxdepth N]\n");
    }
    else if (vfs_strcmp(prog, "tee") == 0)
    {
        sh_puts("usage: tee [-a] [FILE]...\n");
    }
    else
    {
        sh_puts("usage: ");
        sh_puts(prog);
        sh_puts(" [ARGS]...\n");
    }
    return 2;
}

#endif /* SHELL_FILE_COMMON_H */
