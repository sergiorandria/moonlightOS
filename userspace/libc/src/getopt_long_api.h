/*
 * getopt_long_api.h - getopt_long and getopt_long_only entry points.
 *
 * Verbatim split from getopt.c; included only by getopt.c in the
 * libc single-TU build. Not standalone: shares getopt globals and
 * permutation state defined in earlier unity headers.
 */
#ifndef LIBC_GETOPT_LONG_API_H
#define LIBC_GETOPT_LONG_API_H

int getopt_long(int argc, char *const argv[], const char *optstring,
                const struct option *longopts, int *longindex) {
    char **args = (char **)argv;
    if (!argv || !optstring || optind < 1 || !longopts) return -1;
    if (optind < argc && args[optind][0] == '-' && args[optind][1] == '-' &&
        args[optind][2] != '\0') {
        /* Long form: strip "--" in place for the matcher. */
        int idx = optind;
        char *saved = args[idx];
        int r;
        args[idx] = saved + 2;
        r = ml_long_run(argc, argv, optstring, longopts, longindex, 0);
        args[idx] = saved;
        return r;
    }
    return getopt(argc, argv, optstring);
}

int getopt_long_only(int argc, char *const argv[], const char *optstring,
                     const struct option *longopts, int *longindex) {
    char **args = (char **)argv;
    if (!argv || !optstring || optind < 1 || !longopts) return -1;
    if (optind < argc && args[optind][0] == '-' && args[optind][1] != '\0') {
        /* Try a long match first (single '-' counts too). */
        int idx = optind;
        const char *probe =
            args[idx][1] == '-' ? args[idx] + 2 : args[idx] + 1;
        int islong = 0;
        const struct option *o;
        for (o = longopts; o && o->name; o++) {
            if (ml_long_match(probe, o->name)) {
                islong = 1;
                break;
            }
        }
        if (islong) {
            char *saved = args[idx];
            int r;
            args[idx] = (char *)probe;
            r = ml_long_run(argc, argv, optstring, longopts, longindex, 1);
            args[idx] = saved;
            return r;
        }
    }
    return getopt(argc, argv, optstring);
}

#endif /* LIBC_GETOPT_LONG_API_H */
