/*
 * shell_filters_fun.h - rand and banner applets.
 *
 * Verbatim split from shell_filters.h; included only by that header in
 * the shell single-TU build. Not standalone: shares shell engine state,
 * VFS access and filter helpers defined before the include site.
 */
#ifndef SHELL_FILTERS_FUN_H
#define SHELL_FILTERS_FUN_H

static inline int cmd_rand(int argc, char **argv)
{
    static uint32_t seed = 0x12345678;
    seed = seed * 1664525u + 1013904223u;
    int64_t min = 0, max = 65535;
    if (argc == 2)
    {
        shell_eval_expr(argv[1], &max);
    }
    else if (argc >= 3)
    {
        shell_eval_expr(argv[1], &min);
        shell_eval_expr(argv[2], &max);
    }
    if (max < min)
        max = min;
    uint32_t range = (uint32_t)(max - min + 1);
    uint32_t val = (uint32_t)min + (seed % (range ? range : 1));
    sh_print_ulong((unsigned long)val);
    sh_putc('\n');
    return 0;
}

/* 5x5 ASCII banner generator */
static inline int cmd_banner(int argc, char **argv)
{
    if (argc < 2)
    {
        sh_puts("usage: banner <text...>\n");
        return 1;
    }
    for (int row = 0; row < 5; row++)
    {
        for (int a = 1; a < argc; a++)
        {
            for (const char *p = argv[a]; *p; p++)
            {
                char c = *p;
                if (c >= 'a' && c <= 'z')
                    c -= 32;
                if (c == 'M')
                {
                    if (row == 0)
                        sh_puts("#   # ");
                    else if (row == 1)
                        sh_puts("## ## ");
                    else if (row == 2)
                        sh_puts("# # # ");
                    else if (row == 3)
                        sh_puts("#   # ");
                    else
                        sh_puts("#   # ");
                }
                else if (c == 'O')
                {
                    if (row == 0 || row == 4)
                        sh_puts(" ###  ");
                    else
                        sh_puts("#   # ");
                }
                else if (c == 'N')
                {
                    if (row == 0)
                        sh_puts("#   # ");
                    else if (row == 1)
                        sh_puts("##  # ");
                    else if (row == 2)
                        sh_puts("# # # ");
                    else if (row == 3)
                        sh_puts("#  ## ");
                    else
                        sh_puts("#   # ");
                }
                else if (c == 'S')
                {
                    if (row == 0 || row == 2 || row == 4)
                        sh_puts(" #### ");
                    else if (row == 1)
                        sh_puts("#     ");
                    else
                        sh_puts("    # ");
                }
                else if (c == 'H')
                {
                    if (row == 2)
                        sh_puts("##### ");
                    else
                        sh_puts("#   # ");
                }
                else
                {
                    /* Generic block */
                    if (row == 0 || row == 4)
                        sh_puts("##### ");
                    else
                        sh_puts("#   # ");
                }
            }
            sh_puts("  ");
        }
        sh_putc('\n');
    }
    return 0;
}

#endif /* SHELL_FILTERS_FUN_H */
