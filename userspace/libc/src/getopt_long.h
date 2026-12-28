/*
 * getopt_long.h - long-option matcher and runner.
 *
 * Verbatim split from getopt.c; included only by getopt.c in the
 * libc single-TU build. Not standalone: shares getopt globals and
 * permutation state defined in earlier unity headers.
 */
#ifndef LIBC_GETOPT_LONG_H
#define LIBC_GETOPT_LONG_H

/* ---- long options (getopt_long / getopt_long_only) ---- */

#include <getopt.h>

static int ml_long_match(const char *arg, const char *name) {
    size_t n = 0;
    while (arg[n] && arg[n] != '=' && name[n] && arg[n] == name[n]) n++;
    if (arg[n] == '=' || arg[n] == '\0') {
        size_t m = strlen(name);
        if (n == m) return 2; /* exact */
        return 1;             /* prefix */
    }
    return 0;
}

static int ml_long_run(int argc, char *const argv[], const char *optstring,
                       const struct option *longopts, int *longindex,
                       int only) {
    char **args = (char **)argv;
    char *arg = args[optind];
    const struct option *best = 0, *o;
    int best_score = 0, ambiguous = 0, exact = 0;
    const char *eq;
    (void)optstring;
    (void)only;
    for (o = longopts; o && o->name; o++) {
        int m = ml_long_match(arg, o->name);
        if (m == 2) {
            best = o;
            exact = 1;
            break;
        }
        if (m == 1) {
            ambiguous++;
            best = o;
            best_score = 1;
        }
    }
    if (!best) return '?';
    if (ambiguous > 1 && !exact) {
        if (opterr) {
            fputs("option '--", stderr);
            fputs(arg, stderr);
            fputs("' is ambiguous\n", stderr);
        }
        optind++;
        return '?';
    }
    (void)best_score;
    eq = strchr(arg, '=');
    if (longindex) {
        int i = 0;
        for (o = longopts; o && o->name; o++, i++)
            if (o == best) {
                *longindex = i;
                break;
            }
    }
    if (best->has_arg == required_argument || best->has_arg == optional_argument) {
        if (eq) {
            optarg = (char *)eq + 1;
        } else if (best->has_arg == required_argument) {
            optind++;
            if (optind >= argc) {
                if (opterr) {
                    fputs("option '--", stderr);
                    fputs(arg, stderr);
                    fputs("' requires an argument\n", stderr);
                }
                optopt = best->val;
                return optstring && optstring[0] == ':' ? ':' : '?';
            }
            optarg = args[optind];
        } else {
            optarg = 0;
        }
    } else {
        if (eq) {
            if (opterr) {
                fputs("option '--", stderr);
                fputs(arg, stderr);
                fputs("' doesn't allow an argument\n", stderr);
            }
            optind++;
            return '?';
        }
        optarg = 0;
    }
    optind++;
    optopt = best->val;
    if (best->flag) {
        *best->flag = best->val;
        return 0;
    }
    return best->val;
}

#endif /* LIBC_GETOPT_LONG_H */
