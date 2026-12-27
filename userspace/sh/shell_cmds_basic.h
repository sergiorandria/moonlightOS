/*
 * shell_cmds_basic.h - builtin table type and foundational applets.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_CMDS_BASIC_H
#define SHELL_CMDS_BASIC_H

/* ============================================================================
 * Builtin Applet Handlers
 * ============================================================================ */

/* ============================================================================
 * Command table
 *
 * The table itself is defined near the bottom of this header.  It is declared
 * (tentatively) here so `help` and `which` can describe and resolve every
 * builtin from a single source of truth instead of a second hand-kept list.
 * ========================================================================== */

typedef struct
{
    const char *name;
    int (*func)(int argc, char **argv);
    const char *syn; /* one-line help ("[-n] <tx>  print text") */
    int show;        /* 1 = list in `help`; 0 = alias, hidden from the list */
} builtin_cmd_t;

static const builtin_cmd_t shell_builtins[]; /* tentative: filled in below */

static inline const builtin_cmd_t *sh_find_builtin(const char *name)
{
    for (int i = 0; shell_builtins[i].name; i++)
    {
        if (vfs_strcmp(shell_builtins[i].name, name) == 0)
            return &shell_builtins[i];
    }
    return NULL;
}

static inline int cmd_help(int argc, char **argv)
{
    if (argc > 1)
    {
        const builtin_cmd_t *e = sh_find_builtin(argv[1]);
        if (!e || !e->syn)
        {
            sh_puts("moonsh: no help for '");
            sh_puts(argv[1]);
            sh_puts("'\n");
            return 0;
        }
        sh_puts(argv[1]);
        sh_putc(' ');
        sh_puts(e->syn);
        sh_putc('\n');
        return 0;
    }

    sh_puts("moonsh builtins:\n");
    for (int i = 0; shell_builtins[i].name; i++)
    {
        const builtin_cmd_t *e = &shell_builtins[i];
        if (!e->show)
            continue;
        sh_puts("  ");
        sh_puts(e->name);
        int pad = 14 - (int)vfs_strlen(e->name);
        while (pad-- > 0)
            sh_putc(' ');
        sh_puts(e->syn);
        sh_putc('\n');
    }
    return 0;
}

static inline int cmd_echo(int argc, char **argv)
{
    int newline = 1;
    int escape = 0;
    int start = 1;

    while (start < argc && argv[start][0] == '-')
    {
        if (vfs_strcmp(argv[start], "-n") == 0)
        {
            newline = 0;
            start++;
        }
        else if (vfs_strcmp(argv[start], "-e") == 0)
        {
            escape = 1;
            start++;
        }
        else
        {
            break;
        }
    }

    for (int i = start; i < argc; i++)
    {
        const char *s = argv[i];
        while (*s)
        {
            if (escape && *s == '\\')
            {
                s++;
                if (*s == 'n')
                    sh_putc('\n');
                else if (*s == 't')
                    sh_putc('\t');
                else if (*s == 'r')
                    sh_putc('\r');
                else if (*s == 'e')
                    sh_putc('\x1b');
                else if (*s == '\\')
                    sh_putc('\\');
                else if (*s)
                    sh_putc(*s);
                if (*s)
                    s++;
            }
            else
            {
                sh_putc(*s++);
            }
        }
        if (i < argc - 1)
            sh_putc(' ');
    }
    if (newline)
        sh_putc('\n');
    return 0;
}

/* Parse a plain decimal or 0x-hex integer.  Deliberately not
 * shell_eval_expr(): printf/strings call sites would otherwise each inline a
 * copy of the expression parser and blow the 128 KiB user image window. */
static inline SH_NOINLINE int sh_parse_int(const char *s, long *out)
{
    int i = 0, neg = 0;
    unsigned long v = 0;
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (s[i] == '-' || s[i] == '+')
    {
        neg = (s[i] == '-');
        i++;
    }
    if (s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X'))
    {
        i += 2;
        if (!((s[i] >= '0' && s[i] <= '9') || ((s[i] | 0x20) >= 'a' && (s[i] | 0x20) <= 'f')))
            return -1;
        while ((s[i] >= '0' && s[i] <= '9') || ((s[i] | 0x20) >= 'a' && (s[i] | 0x20) <= 'f'))
        {
            int d = (s[i] <= '9') ? s[i] - '0' : ((s[i] | 0x20) - 'a' + 10);
            v = v * 16u + (unsigned long)d;
            i++;
        }
    }
    else
    {
        if (s[i] < '0' || s[i] > '9')
            return -1;
        while (s[i] >= '0' && s[i] <= '9')
        {
            v = v * 10u + (unsigned long)(s[i] - '0');
            i++;
        }
    }
    *out = neg ? -(long)v : (long)v;
    return 0;
}

/* Read one printf argument as an integer (0 when absent or malformed). */
static inline long sh_printf_arg_int(int argc, char **argv, int *argi)
{
    long v = 0;
    if (*argi < argc)
    {
        if (sh_parse_int(argv[*argi], &v) != 0)
            v = 0;
        (*argi)++;
    }
    return v;
}

/* printf <fmt> [args...]: %s %d %i %u %x %X %c %%, with '-'/'0' flags and
 * a numeric field width, plus \n \t \r \e \\ escapes.  The format is re-run
 * while arguments remain, matching POSIX printf. */
static inline int cmd_printf(int argc, char **argv)
{
    if (argc < 2)
        return 0;

    const char *fmt = argv[1];
    int argi = 2;

    do
    {
        const char *f = fmt;
        while (*f)
        {
            if (*f == '\\')
            {
                f++;
                switch (*f)
                {
                case 'n':
                    sh_putc('\n');
                    break;
                case 't':
                    sh_putc('\t');
                    break;
                case 'r':
                    sh_putc('\r');
                    break;
                case 'e':
                    sh_putc('\x1b');
                    break;
                case '\\':
                    sh_putc('\\');
                    break;
                case '\0':
                    sh_putc('\\');
                    f--;
                    break;
                default:
                    sh_putc('\\');
                    sh_putc(*f);
                    break;
                }
                if (*f)
                    f++;
                continue;
            }
            if (*f != '%')
            {
                sh_putc(*f++);
                continue;
            }
            f++; /* past '%' */
            if (*f == '%')
            {
                sh_putc('%');
                f++;
                continue;
            }

            int left = 0, zero = 0;
            while (*f == '-' || *f == '0')
            {
                if (*f == '-')
                    left = 1;
                else
                    zero = 1;
                f++;
            }
            int width = 0;
            while (*f >= '0' && *f <= '9')
            {
                width = width * 10 + (*f - '0');
                f++;
            }

            char num[24];
            int len = 0;
            char one[2] = {'\0', '\0'};
            switch (*f)
            {
            case 's':
            {
                const char *sval = (argi < argc) ? argv[argi++] : "";
                sh_emit_field(sval, (int)vfs_strlen(sval), width, left, 0);
                break;
            }
            case 'd':
            case 'i':
                len = sh_fmt_long(num, sh_printf_arg_int(argc, argv, &argi));
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'u':
                len = sh_fmt_ulong(num, (unsigned long)sh_printf_arg_int(argc, argv, &argi));
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'x':
                len = sh_fmt_hex(num, (unsigned long)sh_printf_arg_int(argc, argv, &argi), 0);
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'X':
                len = sh_fmt_hex(num, (unsigned long)sh_printf_arg_int(argc, argv, &argi), 1);
                sh_emit_field(num, len, width, left, zero);
                break;
            case 'c':
            {
                int have = 0;
                if (argi < argc)
                {
                    one[0] = argv[argi][0];
                    have = (one[0] != '\0');
                    argi++;
                }
                sh_emit_field(one, have ? 1 : 0, width, left, 0);
                break;
            }
            case '\0':
                sh_putc('%');
                f--;
                break;
            default:
                sh_putc('%');
                sh_putc(*f);
                break;
            }
            if (*f)
                f++;
        }
    } while (argi < argc);

    return 0;
}

static inline int cmd_pwd(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    sh_puts(sh_cwd);
    sh_putc('\n');
    return 0;
}

static inline int cmd_cd(int argc, char **argv)
{
    const char *target = (argc > 1) ? argv[1] : "/";
    char resolved[VFS_PATH_MAX];
    vfs_resolve_path(sh_cwd, target, resolved, sizeof(resolved));

    int idx = vfs_find(resolved);
    if (idx < 0 || !vfs_nodes[idx].is_dir)
    {
        sh_puts("cd: no such directory: ");
        sh_puts(target);
        sh_putc('\n');
        return 1;
    }
    vfs_strcpy(sh_cwd, resolved, sizeof(sh_cwd));
    return 0;
}

#endif /* SHELL_CMDS_BASIC_H */
