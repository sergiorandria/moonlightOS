/*
 * shell_exec.h - pipeline executor and line-feed helper.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_EXEC_H
#define SHELL_EXEC_H

/* Pipeline and semicolon command line executor */
void shell_exec_line(const char *line)
{
    if (!vfs_initialized)
        vfs_init();
    shell_bin_sync(); /* /bin exists before the first command runs */
    while (*line == ' ' || *line == '\t')
        line++;
    if (*line == '\0' || *line == '#')
        return;

    /* History expansion */
    if (line[0] == '!')
    {
        const char *exp = NULL;
        if (line[1] == '!')
        {
            int entries = sh_hist_count < SHELL_HIST_MAX ? sh_hist_count : SHELL_HIST_MAX;
            if (entries == 0)
            {
                sh_puts("moonsh: no history yet\n");
                return;
            }
            exp = sh_history_get(entries);
            if (line[2] != '\0' && line[2] != ' ')
            {
                sh_puts("moonsh: use `!!` alone or `!n`\n");
                return;
            }
        }
        else
        {
            int64_t n = 0;
            if (shell_eval_expr(line + 1, &n) != 0 || n <= 0)
            {
                sh_puts("moonsh: use `!!` or `!n` (n >= 1)\n");
                return;
            }
            exp = sh_history_get((int)n);
            if (!exp)
            {
                sh_puts("moonsh: no such history entry\n");
                return;
            }
        }
        sh_puts(exp);
        sh_putc('\n');
        sh_history_add(exp);
        shell_exec_line(exp);
        return;
    }

    sh_history_add(line);

    /* Variable expansion is deferred to each simple command (below) so that
     * `export X=1; echo $X` and `cmd; echo $?` observe fresh values.  Work on
     * a mutable copy of the raw line: quotes must survive the split scans. */
    char exp_line[SHELL_LINE_MAX];
    vfs_strcpy(exp_line, line, sizeof(exp_line));

    /* Split on semicolons ';' outside quotes */
    char *cmd_ptr = exp_line;
    while (*cmd_ptr)
    {
        char *semicolon = cmd_ptr;
        int in_q = 0;
        while (*semicolon)
        {
            if (*semicolon == '\'' || *semicolon == '\"')
            {
                if (in_q == *semicolon)
                    in_q = 0;
                else if (in_q == 0)
                    in_q = *semicolon;
            }
            else if (!in_q && *semicolon == ';')
            {
                break;
            }
            semicolon++;
        }
        if (*semicolon == ';')
            *semicolon++ = '\0';

        /* Check for pipe '|' outside quotes (and not ||) */
        char *pipe_sym = NULL;
        in_q = 0;
        for (char *s = cmd_ptr; *s; s++)
        {
            if (*s == '\'' || *s == '\"')
            {
                if (in_q == *s)
                    in_q = 0;
                else if (in_q == 0)
                    in_q = *s;
            }
            else if (!in_q && *s == '|' && *(s + 1) != '|' && (s == cmd_ptr || *(s - 1) != '|'))
            {
                pipe_sym = s;
                break;
            }
        }

        if (pipe_sym)
        {
            *pipe_sym++ = '\0';

            /* Collect all pipe segments (quote-aware) so a | b | c ...
             * chains left-to-right. Segments share two alternating
             * buffers: seg i reads the buffer seg i-1 wrote, so input
             * is never clobbered by its own stage's output. */
            char *segs[SHELL_ARGS_MAX];
            int nseg = 0;
            segs[nseg++] = cmd_ptr;
            segs[nseg++] = pipe_sym;
            {
                int in_q2 = 0;
                for (char *s = pipe_sym; *s && nseg < SHELL_ARGS_MAX; s++)
                {
                    if (*s == '\'' || *s == '\"')
                    {
                        if (in_q2 == *s)
                            in_q2 = 0;
                        else if (in_q2 == 0)
                            in_q2 = *s;
                    }
                    else if (!in_q2 && *s == '|' && *(s + 1) != '|' &&
                             (s == pipe_sym || *(s - 1) != '|'))
                    {
                        *s = '\0';
                        segs[nseg++] = s + 1;
                    }
                }
            }

            shell_out_t old_out = sh_out_active;
            const char *stage_in = NULL;
            int stage_in_len = 0;
            for (int si = 0; si < nseg; si++)
            {
                int last = (si == nseg - 1);
                char *stage_buf = (si % 2 == 0) ? sh_pipe_buffer : sh_pipe_buffer2;
                if (!last)
                {
                    /* Intermediate stage: capture output */
                    sh_out_active.mode = OUT_BUFFER;
                    sh_out_active.buf = stage_buf;
                    sh_out_active.buf_pos = 0;
                    sh_out_active.buf_max = sizeof(sh_pipe_buffer);
                    stage_buf[0] = '\0';
                }
                else
                {
                    /* Final stage: normal destination (TTY / redirection) */
                    sh_out_active = old_out;
                }
                sh_stdin_data = stage_in;
                sh_stdin_len = stage_in_len;
                sh_stdin_pos = 0;

                char stage_exp[SHELL_LINE_MAX];
                sh_expand_vars(segs[si], stage_exp, sizeof(stage_exp));
                shell_exec_single_cmd(stage_exp);

                if (!last)
                {
                    stage_in_len = sh_out_active.buf_pos;
                    stage_in = stage_buf;
                    sh_pipe_len = stage_in_len;
                }
            }
            sh_out_active = old_out;
            sh_stdin_data = NULL;
            sh_stdin_len = 0;
        }
        else
        {
            char stage_exp[SHELL_LINE_MAX];
            sh_expand_vars(cmd_ptr, stage_exp, sizeof(stage_exp));
            shell_exec_single_cmd(stage_exp);
        }

        cmd_ptr = semicolon;
    }
}

/* Feed chunk helper for compatibility with tests */
static char sh_feed_buf[SHELL_LINE_MAX];
static unsigned sh_feed_len = 0;

int sh_feed(const char *chunk, unsigned n)
{
    if (!chunk || n > 16u)
        return -1;
    int dispatched = 0;
    for (unsigned i = 0; i < n; i++)
    {
        if (sh_feed_len >= (unsigned)SHELL_LINE_MAX - 1u)
        {
            sh_feed_len = 0;
            sh_feed_buf[0] = '\0';
            sh_puts("SH: line too long\n");
            return -1;
        }
        sh_feed_buf[sh_feed_len++] = chunk[i];
        if (chunk[i] == '\n')
        {
            sh_feed_buf[sh_feed_len - 1u] = '\0';
            shell_exec_line(sh_feed_buf);
            sh_feed_buf[0] = '\0';
            sh_feed_len = 0;
            dispatched++;
        }
    }
    return dispatched;
}

#endif /* SHELL_EXEC_H */
