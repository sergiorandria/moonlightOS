/*
 * shell_env.h - environment, aliases, history, expansion and tokenization.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_ENV_H
#define SHELL_ENV_H

/* Shell environment variables and working directory */
typedef struct
{
    char name[32];
    char val[64];
    int in_use;
} shell_env_t;

typedef struct
{
    char name[32];
    char val[64];
    int in_use;
} shell_alias_t;

static shell_env_t sh_envs[SHELL_ENV_MAX];
static shell_alias_t sh_aliases[SHELL_ALIAS_MAX];
static char sh_cwd[VFS_PATH_MAX] = "/";
static int sh_last_status = 0;
/* `exit`/`quit` leave the shell instead of only printing a farewell. The
 * TTY loop (shell_tty.c) checks this after every command and terminates the
 * thread; a `source` script consumes it at its own level, so an exit in a
 * script ends the script rather than the session. */
static int sh_exit_requested = 0;

static inline void sh_env_init(void)
{
    for (int i = 0; i < SHELL_ENV_MAX; i++)
        sh_envs[i].in_use = 0;
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
        sh_aliases[i].in_use = 0;
}

static inline const char *sh_getenv(const char *name)
{
    if (!name)
        return "";
    if (vfs_strcmp(name, "?") == 0)
    {
        /* Full decimal exit status (not a single masked digit): callers
         * rely on $? to see the real code, e.g. 127 for an unknown
         * command. */
        static char sbuf[16];
        char tmp[12];
        int k = 0, n = 0;
        int v = sh_last_status;
        unsigned int u;
        if (v < 0)
        {
            sbuf[k++] = '-';
            u = (unsigned int)(-(v + 1)) + 1u; /* avoid -INT_MIN overflow */
        }
        else
        {
            u = (unsigned int)v;
        }
        if (u == 0)
            tmp[n++] = '0';
        while (u > 0 && n < 11)
        {
            tmp[n++] = (char)('0' + (u % 10u));
            u /= 10u;
        }
        while (n > 0)
            sbuf[k++] = tmp[--n];
        sbuf[k] = '\0';
        return sbuf;
    }
    if (vfs_strcmp(name, "$") == 0)
        return "1"; /* TID 1 */
    if (vfs_strcmp(name, "USER") == 0)
        return "root";
    if (vfs_strcmp(name, "HOSTNAME") == 0)
        return "moonlight";
    if (vfs_strcmp(name, "PWD") == 0)
        return sh_cwd;
    if (vfs_strcmp(name, "VERSION") == 0)
        return "0.3.0";
    if (vfs_strcmp(name, "ARCH") == 0)
        return "riscv64";

    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (sh_envs[i].in_use && vfs_strcmp(sh_envs[i].name, name) == 0)
        {
            return sh_envs[i].val;
        }
    }
    return "";
}

static inline void sh_setenv(const char *name, const char *val)
{
    if (!name || !*name)
        return;
    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (sh_envs[i].in_use && vfs_strcmp(sh_envs[i].name, name) == 0)
        {
            vfs_strcpy(sh_envs[i].val, val ? val : "", sizeof(sh_envs[i].val));
            return;
        }
    }
    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (!sh_envs[i].in_use)
        {
            sh_envs[i].in_use = 1;
            vfs_strcpy(sh_envs[i].name, name, sizeof(sh_envs[i].name));
            vfs_strcpy(sh_envs[i].val, val ? val : "", sizeof(sh_envs[i].val));
            return;
        }
    }
}

static inline void sh_unsetenv(const char *name)
{
    if (!name)
        return;
    for (int i = 0; i < SHELL_ENV_MAX; i++)
    {
        if (sh_envs[i].in_use && vfs_strcmp(sh_envs[i].name, name) == 0)
        {
            sh_envs[i].in_use = 0;
            return;
        }
    }
}

static inline const char *sh_get_alias(const char *name)
{
    if (!name)
        return NULL;
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
    {
        if (sh_aliases[i].in_use && vfs_strcmp(sh_aliases[i].name, name) == 0)
        {
            return sh_aliases[i].val;
        }
    }
    return NULL;
}

static inline void sh_set_alias(const char *name, const char *val)
{
    if (!name || !*name)
        return;
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
    {
        if (sh_aliases[i].in_use && vfs_strcmp(sh_aliases[i].name, name) == 0)
        {
            vfs_strcpy(sh_aliases[i].val, val ? val : "", sizeof(sh_aliases[i].val));
            return;
        }
    }
    for (int i = 0; i < SHELL_ALIAS_MAX; i++)
    {
        if (!sh_aliases[i].in_use)
        {
            sh_aliases[i].in_use = 1;
            vfs_strcpy(sh_aliases[i].name, name, sizeof(sh_aliases[i].name));
            vfs_strcpy(sh_aliases[i].val, val ? val : "", sizeof(sh_aliases[i].val));
            return;
        }
    }
}

/* History */
static char sh_hist[SHELL_HIST_MAX][SHELL_LINE_MAX];
static int sh_hist_count = 0;
static unsigned long sh_stat_lines = 0;
static unsigned long sh_stat_chars = 0;

static inline void sh_history_add(const char *line)
{
    if (!line || *line == '\0')
        return;
    if (sh_hist_count > 0)
    {
        const char *prev = sh_hist[(sh_hist_count - 1) % SHELL_HIST_MAX];
        if (vfs_strcmp(line, prev) == 0)
            return;
    }
    if (sh_hist_count < 1000000)
        sh_hist_count++;
    if (sh_hist_count <= SHELL_HIST_MAX)
    {
        vfs_strcpy(sh_hist[sh_hist_count - 1], line, SHELL_LINE_MAX);
    }
    else
    {
        for (int i = 0; i < SHELL_HIST_MAX - 1; i++)
        {
            vfs_strcpy(sh_hist[i], sh_hist[i + 1], SHELL_LINE_MAX);
        }
        vfs_strcpy(sh_hist[SHELL_HIST_MAX - 1], line, SHELL_LINE_MAX);
    }
}

static inline const char *sh_history_get(int n)
{
    int entries = sh_hist_count < SHELL_HIST_MAX ? sh_hist_count : SHELL_HIST_MAX;
    if (n < 1 || n > entries)
        return NULL;
    return sh_hist[n - 1];
}

void shell_test_reset(void)
{
    for (int i = 0; i < SHELL_HIST_MAX; i++)
    {
        sh_hist[i][0] = '\0';
    }
    sh_hist_count = 0;
    sh_stat_lines = 0;
    sh_stat_chars = 0;
    sh_last_status = 0;
    sh_pipe_len = 0;
    vfs_strcpy(sh_cwd, "/", sizeof(sh_cwd));
    vfs_init();
    sh_env_init();
}

/* Variable expansion ($VAR and ${VAR}) */
static inline void sh_expand_vars(const char *in, char *out, int max_out)
{
    int i = 0, j = 0;
    int in_single = 0, in_double = 0;
    while (in[i] && j < max_out - 1)
    {
        char c = in[i];

        if (in_single)
        {
            out[j++] = in[i++];
            if (c == '\'')
                in_single = 0;
            continue;
        }
        if (c == '\'')
        {
            if (!in_double)
                in_single = 1; /* inside "..." a ' is literal */
            out[j++] = in[i++];
            continue;
        }
        if (c == '"')
        {
            in_double = !in_double;
            out[j++] = in[i++];
            continue;
        }
        if (c == '\\' && in[i + 1] && (in[i + 1] == '$' || in[i + 1] == '"' || in[i + 1] == '\'' ||
                                       in[i + 1] == '\\'))
        {
            out[j++] = in[i + 1]; /* \$ -> literal $, etc. */
            i += 2;
            continue;
        }
        if (c != '$')
        {
            out[j++] = in[i++];
            continue;
        }

        /* '$': expand (unquoted or inside "..."). */
        i++;
        char var_name[32];
        int vi = 0;
        int braced = 0;
        if (in[i] == '{')
        {
            braced = 1;
            i++;
        }

        if (in[i] == '?' || in[i] == '$')
        {
            var_name[vi++] = in[i++];
        }
        else
        {
            while (in[i] &&
                   ((in[i] >= 'a' && in[i] <= 'z') || (in[i] >= 'A' && in[i] <= 'Z') ||
                    (in[i] >= '0' && in[i] <= '9') || in[i] == '_') &&
                   vi < 31)
            {
                var_name[vi++] = in[i++];
            }
        }
        if (braced && in[i] == '}')
            i++;
        var_name[vi] = '\0';

        if (vi == 0 && !braced)
        {
            out[j++] = '$'; /* lone '$' (incl. unsupported $(( ))) stays literal */
            continue;
        }

        const char *val = sh_getenv(var_name);
        while (*val && j < max_out - 1)
        {
            out[j++] = *val++;
        }
    }
    out[j] = '\0';
}

/* Argument tokenizer supporting single/double quotes */
static inline int sh_tokenize(char *line, char **argv, int max_args)
{
    int argc = 0;
    char *p = line;

    while (*p && argc < max_args - 1)
    {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p || *p == '#')
            break; /* comment starts with # */

        char *token_start = p;
        char *write_p = p;
        char quote = 0;

        while (*p)
        {
            if (quote)
            {
                if (*p == quote)
                {
                    quote = 0;
                    p++;
                }
                else
                {
                    *write_p++ = *p++;
                }
            }
            else
            {
                if (*p == '\'' || *p == '\"')
                {
                    quote = *p++;
                }
                else if (*p == ' ' || *p == '\t')
                {
                    break;
                }
                else
                {
                    *write_p++ = *p++;
                }
            }
        }
        int had_more = (*p != '\0');
        *write_p = '\0';
        argv[argc++] = token_start;
        if (had_more)
            p++;
    }
    argv[argc] = NULL;
    return argc;
}

/* Forward declaration for recursive / script line execution */
void shell_exec_line(const char *line);

#endif /* SHELL_ENV_H */
