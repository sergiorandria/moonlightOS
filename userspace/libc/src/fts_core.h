/*
 * fts_core.h - traversal state, path helpers and entry emission.
 *
 * Verbatim split from fts.c; included only by fts.c in the libc
 * single-TU build. Not standalone: shares traversal state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_FTS_CORE_H
#define LIBC_FTS_CORE_H

typedef struct {
    DIR *d;
    char *path;          /* heap copy of the dir path */
    struct stat st;      /* dir stat for the DP marker */
    FTSENT *parent_link; /* not dereferenced, informational */
    int level;
} ml_frame_t;

struct _FTS {
    int options;
    int (*cmp)(const FTSENT **, const FTSENT **);
    char **roots;
    int nroot;
    int rpos;
    ml_frame_t *stack;
    int depth;
    int cap;
    dev_t *adev;
    ino_t *aino;
    int anc_n;
    int anc_cap;
    FTSENT cur;
    struct stat cur_st;
    char cur_path[512];
    char cur_acc[512];
    /* children snapshot: heap entries + heap strings + stats */
    FTSENT *kids;
    char *kid_paths;
    struct stat *kid_stats;
    int nkids;
    int skip_next;
};

static int ml_is_dot(const char *n) {
    return (n[0] == '.' && (n[1] == 0 ||
                            (n[1] == '.' && n[2] == 0)));
}

static void ml_join(char *o, size_t cap, const char *a, const char *b) {
    size_t i = 0;
    while (*a && i + 1 < cap) o[i++] = *a++;
    if (i > 0 && o[i - 1] != '/' && i + 1 < cap) o[i++] = '/';
    while (*b && i + 1 < cap) o[i++] = *b++;
    o[i] = '\0';
}

static int ml_stat_path(FTS *f, const char *p, struct stat *st) {
    if (f->options & (FTS_LOGICAL | FTS_COMFOLLOW)) return stat(p, st);
    return lstat(p, st);
}

static int ml_on_cycle(FTS *f, dev_t d, ino_t ino) {
    int i;
    for (i = 0; i < f->anc_n; i++)
        if (f->adev[i] == d && f->aino[i] == ino) return 1;
    return 0;
}

static int ml_push_anc(FTS *f, dev_t d, ino_t ino) {
    if (f->anc_n == f->anc_cap) {
        int nc = f->anc_cap ? f->anc_cap * 2 : 16;
        dev_t *nd = realloc(f->adev, (size_t)nc * sizeof(*nd));
        ino_t *ni;
        if (!nd) return -1;
        ni = realloc(f->aino, (size_t)nc * sizeof(*ni));
        if (!ni) {
            free(nd);
            return -1;
        }
        f->adev = nd;
        f->aino = ni;
        f->anc_cap = nc;
    }
    f->adev[f->anc_n] = d;
    f->aino[f->anc_n] = ino;
    f->anc_n++;
    return 0;
}

static int ml_push_frame(FTS *f, DIR *d, const char *path,
                         const struct stat *st, int level) {
    char *cp;
    if (f->depth == f->cap) {
        int nc = f->cap ? f->cap * 2 : 16;
        ml_frame_t *ns =
            realloc(f->stack, (size_t)nc * sizeof(*ns));
        if (!ns) return -1;
        f->stack = ns;
        f->cap = nc;
    }
    cp = strdup(path);
    if (!cp) return -1;
    f->stack[f->depth].d = d;
    f->stack[f->depth].path = cp;
    if (st) f->stack[f->depth].st = *st;
    else memset(&f->stack[f->depth].st, 0, sizeof(struct stat));
    f->stack[f->depth].parent_link = 0;
    f->stack[f->depth].level = level;
    f->depth++;
    return 0;
}

static FTSENT *ml_emit(FTS *f, const char *path, int level, int info,
                       const struct stat *st) {
    const char *b;
    strncpy(f->cur_path, path, sizeof(f->cur_path) - 1);
    f->cur_path[sizeof(f->cur_path) - 1] = '\0';
    strncpy(f->cur_acc, path, sizeof(f->cur_acc) - 1);
    f->cur_acc[sizeof(f->cur_acc) - 1] = '\0';
    b = strrchr(f->cur_path, '/');
    f->cur.fts_path = f->cur_path;
    f->cur.fts_accpath = f->cur_acc;
    f->cur.fts_name = b ? b + 1 : f->cur_path;
    f->cur.fts_level = level;
    f->cur.fts_info = info;
    if (st) {
        f->cur_st = *st;
        f->cur.fts_statp = &f->cur_st;
    } else {
        f->cur.fts_statp = 0;
    }
    f->cur.fts_link = 0;
    f->cur.fts_parent = 0;
    f->cur.fts_pointer = 0;
    f->cur.fts_number = 0;
    return &f->cur;
}

#endif /* LIBC_FTS_CORE_H */
