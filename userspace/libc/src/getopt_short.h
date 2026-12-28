/*
 * getopt_short.h - permuting short-option parser.
 *
 * Verbatim split from getopt.c; included only by getopt.c in the
 * libc single-TU build. Not standalone: shares getopt globals and
 * permutation state defined in earlier unity headers.
 */
#ifndef LIBC_GETOPT_SHORT_H
#define LIBC_GETOPT_SHORT_H

int getopt(int argc, char *const argv[], const char *optstring) {
    char **args = (char **)argv;
    const char *oli = optstring;
    int reorder = 0, colon = 0;
    char *arg;
    const char *o;
    if (!argv || !optstring || optind < 1) return -1;
    if (optind == 1) {
        /* Fresh parse (also the initial state): clear all statics. */
        go_first = go_last = 1;
        go_next = 1;
        go_stop = 0;
        go_end = -1;
    }
    if (go_end < 0) go_end = argc;
    if (oli[0] == '-' || oli[0] == '+') {
        reorder = oli[0];
        oli++;
    }
    if (oli[0] == ':') {
        colon = 1;
        oli++;
    }
    if (reorder == 0 && getenv("POSIXLY_CORRECT")) reorder = '+';
    for (;;) {
        if (go_stop || optind >= go_end) {
            /* End: park a pending run at the tail, in order, and point
             * optind at its start (first operand). */
            if (go_first != go_last && go_last != optind)
                go_exchange(args, optind);
            if (go_first != go_last) {
                optind = go_end - (go_last - go_first);
                go_first = optind;
                go_last = go_end;
            }
            return -1;
        }
        arg = args[optind];
        if (go_next == 1) {
            if (strcmp(arg, "--") == 0) {
                /* Excise "--": shift the tail left; skipped run plus
                 * operands are already contiguous and ordered, so the
                 * run dissolves (no exchange) and optind aims at the
                 * first operand. */
                int first = go_first, i;
                for (i = optind; i + 1 < go_end; i++)
                    args[i] = args[i + 1];
                go_end--;
                go_stop = 1;
                go_first = go_last = go_end;
                optind = first;
                return -1;
            }
            if (!go_isopt(arg)) {
                if (reorder == '-') {
                    optarg = arg;
                    optind++;
                    return 1;
                }
                if (reorder == '+') return -1;
                /* Permute: extend the pending run over this element. */
                if (go_first != go_last && go_last != optind)
                    go_exchange(args, optind);
                else if (go_first == go_last)
                    go_first = optind;
                go_last = optind + 1;
                optind++;
                continue;
            }
        }
        /* An option element, parsed in place (adjacency preserved). */
        optopt = arg[go_next];
        o = strchr(oli, optopt);
        if (!o || optopt == ':') {
            if (opterr) {
                fputs("invalid option -- ", stderr);
                fputc(optopt, stderr);
                fputc('\n', stderr);
            }
            if (arg[++go_next] == '\0') {
                optind++;
                go_next = 1;
            }
            return '?';
        }
        if (o[1] == ':') {
            if (arg[go_next + 1] != '\0') {
                optarg = &arg[go_next + 1];
            } else {
                optind++;
                if (optind >= go_end) {
                    if (opterr) {
                        fputs("option requires an argument -- ", stderr);
                        fputc(optopt, stderr);
                        fputc('\n', stderr);
                    }
                    go_next = 1;
                    return colon ? ':' : '?';
                }
                optarg = args[optind];
            }
            go_next = 1;
            optind++;
        } else {
            if (arg[++go_next] == '\0') {
                optind++;
                go_next = 1;
            }
        }
        return o[0];
    }
}

#endif /* LIBC_GETOPT_SHORT_H */
