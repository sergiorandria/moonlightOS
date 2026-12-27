/*
 * shell_file_cat.h - cat applet.
 *
 * Verbatim split from shell_file.h; included only by shell_file.h in the
 * shell single-TU build. Not standalone: it relies on shell_core engine
 * primitives and helpers defined before the include site.
 */
#ifndef SHELL_FILE_CAT_H
#define SHELL_FILE_CAT_H

/*
 * cmd_cat (BusyBox 1_36_stable coreutils/cat.c compat).
 *
 * Mimics cat.c option handling and output: combined shorts parsed
 * getopt32-style, then catv()/print_numbered_lines-style emission with a
 * number_state equivalent (width 6 right-aligned, start 1, inc 1, tab
 * separator). `-b` numbers only non-blank lines and overrides `-n` on
 * blanks; `-s` squeezes adjacent blank lines (squeezed lines emit nothing,
 * not even a number); `-E` prints `$` at each line end. `-A`/`-e` imply
 * `-E` only (`-A == -vET` upstream; `-v`/`-T` are text no-ops on ramfs),
 * `-v`/`-T`/`-t`/`-u` are accepted no-ops so valid BusyBox invocations
 * do not trip the unknown-option path.
 *
 * Stdin default follows open_or_warn_stdin: no operands (or `--` alone)
 * reads pipe stdin (`sh_stdin_data`), as does a lone `-` operand; bare
 * `cat` with no pipe data prints nothing and succeeds (cannot block).
 * Multi-file loop continues on error with an accumulated exit code
 * (G.exit_code pattern): one missing entry still prints the others and
 * returns 1.
 *
 * Deliberate deviations: whole-file VFS_FILE_MAX buffering instead of
 * bb_cat streaming (ramfs bound); squeeze/line-number state is continuous
 * across files in one invocation (GNU-style); unterminated trailing input
 * still gets a closing newline (legacy moonsh display old tests rely on).
 */
/*
 * Pipe-stdin length: exact engine count (sh_pipe_len set by the pipe
 * driver). Former strlen() fallback removed 2026-10-07 after the
 * shell_exec_single_cmd save/restore-clobber fix: the unconditional
 * `sh_out_active = old_out` wiped stage-1 buf_pos back to 0, so
 * sh_stdin_len read 0 with data present. The restore is now guarded
 * by did_redir, so this is exact; keep the NULL guard only.
 */
static inline int sh_cat_stdin_len(void)
{
    if (!sh_stdin_data)
        return 0;
    return sh_stdin_len;
}

static inline void sh_cat_print_numbered(unsigned long n)
{
    char digits[24];
    int nd = 0;
    unsigned long t = n;
    if (t == 0)
    {
        digits[nd++] = '0';
    }
    else
    {
        while (t > 0 && nd < 23)
        {
            digits[nd++] = (char)('0' + (t % 10));
            t /= 10;
        }
    }
    for (int i = nd; i < 6; i++)
        sh_putc(' ');
    for (int i = nd - 1; i >= 0; i--)
        sh_putc(digits[i]);
    sh_putc('\t');
}

static inline void sh_cat_emit(const char *data, int len, int opt_b, int opt_n, int opt_s,
                               int opt_e, unsigned long *lineno, int *prev_blank)
{
    int pos = 0;
    while (pos < len)
    {
        int eol = pos;
        while (eol < len && data[eol] != '\n')
            eol++;
        int has_nl = (eol < len);
        int blank = (eol == pos);
        /* -s: squeezed repeats emit nothing, not even a number. */
        if (!(opt_s && blank && *prev_blank))
        {
            if (opt_b ? !blank : opt_n)
                sh_cat_print_numbered((*lineno)++);
            for (int i = pos; i < eol; i++)
                sh_putc(data[i]);
            if (opt_e)
                sh_putc('$');
            sh_putc('\n');
        }
        *prev_blank = blank;
        pos = has_nl ? eol + 1 : len;
    }
}

static inline int cmd_cat(int argc, char **argv)
{
    int opt_n = 0, opt_b = 0, opt_s = 0, opt_e = 0, opt_x = 0;
    int start = 1;

    while (start < argc && argv[start][0] == '-' && argv[start][1] != '\0' &&
           vfs_strcmp(argv[start], "--") != 0 && vfs_strcmp(argv[start], "-") != 0)
    {
        for (int k = 1; argv[start][k]; k++)
        {
            switch (argv[start][k])
            {
            case 'x': /* readback hex mode (gui/readback.h): markers + hex */
                opt_x = 1;
                break;
            case 'n':
                opt_n = 1;
                break;
            case 'b':
                opt_b = 1;
                break;
            case 's':
                opt_s = 1;
                break;
            case 'E':
                opt_e = 1;
                break;
            case 'A': /* -A == -vET upstream; only the -E effect applies */
            case 'e': /* -e == -vE upstream; only the -E effect applies */
                opt_e = 1;
                break;
            case 'v': /* accepted no-ops: ramfs files are plain text */
            case 'T':
            case 't':
            case 'u':
                break;
            default:
                return sh_unknown_opt("cat", argv[start][k]);
            }
        }
        start++;
    }
    if (start < argc && vfs_strcmp(argv[start], "--") == 0)
        start++;

    unsigned long lineno = 1; /* number_state start=1, inc=1 */
    int prev_blank = 0;
    int rc = 0;

    /* No operands: default stdin (cat.c: *--argv = "-"). */
    if (start >= argc)
    {
        if (sh_stdin_data)
            sh_cat_emit(sh_stdin_data, sh_cat_stdin_len(), opt_b, opt_n, opt_s, opt_e, &lineno,
                        &prev_blank);
        return 0;
    }

    for (int a = start; a < argc; a++)
    {
        /* Lone "-" reads pipe stdin (open_or_warn_stdin pattern). */
        if (vfs_strcmp(argv[a], "-") == 0)
        {
            if (sh_stdin_data)
                sh_cat_emit(sh_stdin_data, sh_cat_stdin_len(), opt_b, opt_n, opt_s, opt_e, &lineno,
                            &prev_blank);
            continue;
        }

        char resolved[VFS_PATH_MAX];
        vfs_resolve_path(sh_cwd, argv[a], resolved, sizeof(resolved));

        int idx = vfs_find(resolved);
        if (idx < 0 || vfs_nodes[idx].is_dir)
        {
            if (opt_x)
                sh_puts("<<MOONREAD>>\n<</MOONREAD 1>>\n"); /* gui readback: clean markers, no prose between */
            else
                sh_file_error("cat", argv[a], "No such file or directory");
            rc = 1;
            continue;
        }

        char buf[VFS_FILE_MAX];
        int len = vfs_read_file(idx, buf, sizeof(buf));
        if (len < 0)
        {
            if (opt_x)
                sh_puts("<<MOONREAD>>\n<</MOONREAD 1>>\n");
            rc = 1;
            continue;
        }
        if (opt_x)
        {
            /* Hex dump between markers for the display server's readback
             * capture (userspace/gui/readback.h): 16 bytes per line. */
            static const char hexd[] = "0123456789abcdef";
            int i2;
            sh_puts("<<MOONREAD>>\n");
            for (i2 = 0; i2 < len; i2++)
            {
                sh_putc(hexd[((uint8_t)buf[i2] >> 4) & 0xF]);
                sh_putc(hexd[(uint8_t)buf[i2] & 0xF]);
                if ((i2 & 15) == 15 || i2 + 1 == len)
                    sh_putc('\n');
            }
            sh_puts("<</MOONREAD 0>>\n");
            continue;
        }
        sh_cat_emit(buf, len, opt_b, opt_n, opt_s, opt_e, &lineno, &prev_blank);
    }
    return rc;
}

#endif /* SHELL_FILE_CAT_H */
