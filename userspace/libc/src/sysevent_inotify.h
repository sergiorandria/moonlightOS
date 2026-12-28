/*
 * sysevent_inotify.h - inotify watches, snapshots and event synthesis.
 *
 * Verbatim split from sysevent.c; included only by sysevent.c in the libc
 * single-TU build. Not standalone: shares managed-fd table helpers and
 * lock functions defined in earlier unity headers.
 */
#ifndef LIBC_SYSEVENT_INOTIFY_H
#define LIBC_SYSEVENT_INOTIFY_H

/* ================= inotify ================= */

struct ml_watch {
    int wd;
    char path[256];
    uint32_t mask;
    int isdir;
    int exists;
    uint64_t size;
    int64_t mtime;
    unsigned mode;
    char *kids;      /* dir child namelist snapshot */
    size_t nkids;
    struct ml_watch *next;
};

static int ml_ino_snapshot(ml_watch_t *w) {
    struct stat st;
    int use_lstat = (w->mask & IN_DONT_FOLLOW) != 0;
    int r = use_lstat ? lstat(w->path, &st) : stat(w->path, &st);
    if (r != 0) {
        w->exists = 0;
        return -1;
    }
    w->exists = 1;
    w->isdir = S_ISDIR(st.st_mode);
    w->size = (uint64_t)st.st_size;
    w->mtime = (int64_t)st.st_mtime;
    w->mode = st.st_mode;
    return 0;
}

static void ml_ino_emit(ml_mfd_t *e, int wd, uint32_t mask, const char *name) {
    size_t namlen = name ? strlen(name) : 0;
    size_t total = sizeof(struct inotify_event) + namlen + 1;
    unsigned char *nb;
    struct inotify_event *ev;
    if (e->u.ino.plen + total > 65536) return;
    if (e->u.ino.plen + total > e->u.ino.pcap) {
        size_t nc = e->u.ino.pcap ? e->u.ino.pcap * 2 : 1024;
        while (nc < e->u.ino.plen + total) nc *= 2;
        nb = realloc(e->u.ino.pending, nc);
        if (!nb) return;
        e->u.ino.pending = nb;
        e->u.ino.pcap = nc;
    }
    ev = (struct inotify_event *)(e->u.ino.pending + e->u.ino.plen);
    ev->wd = wd;
    ev->mask = mask;
    ev->cookie = 0;
    ev->len = (uint32_t)(namlen + 1);
    if (name) memcpy(ev->name, name, namlen + 1);
    else ev->name[0] = '\0';
    e->u.ino.plen += total;
}

static void ml_ino_scan_dir(ml_mfd_t *e, ml_watch_t *w) {
    /* Diff the directory namelist against the snapshot. */
    DIR *d = opendir(w->path);
    char names[64][32];
    int nnames = 0, i;
    struct dirent *de;
    if (!d) {
        if (w->exists) {
            w->exists = 0;
            ml_ino_emit(e, w->wd, IN_DELETE_SELF, 0);
        }
        return;
    }
    if (!w->exists) {
        closedir(d);
        return; /* was deleted; DELETE_SELF already emitted */
    }
    while ((de = readdir(d)) != 0 && nnames < 64) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        strncpy(names[nnames], de->d_name, 31);
        names[nnames][31] = '\0';
        nnames++;
    }
    closedir(d);
    /* Created: in snapshot? no. Deleted: in old kids but gone. */
    {
        char *old = w->kids;
        size_t nold = w->nkids, j;
        for (i = 0; i < nnames; i++) {
            int found = 0;
            for (j = 0; j < nold; j++)
                if (strcmp(old + j * 32, names[i]) == 0) {
                    found = 1;
                    break;
                }
            if (!found) ml_ino_emit(e, w->wd, IN_CREATE, names[i]);
        }
        for (j = 0; j < nold; j++) {
            int found = 0;
            for (i = 0; i < nnames; i++)
                if (strcmp(old + j * 32, names[i]) == 0) {
                    found = 1;
                    break;
                }
            if (!found) ml_ino_emit(e, w->wd, IN_DELETE, old + j * 32);
        }
        free(w->kids);
        w->kids = 0;
        w->nkids = 0;
        if (nnames) {
            w->kids = malloc((size_t)nnames * 32);
            if (w->kids) {
                for (i = 0; i < nnames; i++) memcpy(w->kids + i * 32, names[i], 32);
                w->nkids = (size_t)nnames;
            }
        }
    }
}

static void ml_ino_check(ml_mfd_t *e, ml_watch_t *w) {
    struct stat st;
    int use_lstat = (w->mask & IN_DONT_FOLLOW) != 0;
    int r = use_lstat ? lstat(w->path, &st) : stat(w->path, &st);
    int was = w->exists;
    if (r != 0) {
        if (was) {
            w->exists = 0;
            ml_ino_emit(e, w->wd, IN_DELETE_SELF, 0);
            if (w->mask & IN_ONESHOT) {
                w->mask = 0;
            }
        }
        return;
    }
    if (!was) {
        /* Reappeared: treat as fresh baseline (no event: it was
         * reported deleted already). */
        w->exists = 1;
        w->isdir = S_ISDIR(st.st_mode);
        w->size = (uint64_t)st.st_size;
        w->mtime = (int64_t)st.st_mtime;
        w->mode = st.st_mode;
        return;
    }
    if (!w->isdir) {
        if ((uint64_t)st.st_size != w->size ||
            (int64_t)st.st_mtime != w->mtime)
            ml_ino_emit(e, w->wd, IN_MODIFY, 0);
        else if (st.st_mode != w->mode)
            ml_ino_emit(e, w->wd, IN_ATTRIB, 0);
        w->size = (uint64_t)st.st_size;
        w->mtime = (int64_t)st.st_mtime;
        w->mode = st.st_mode;
    } else {
        ml_ino_scan_dir(e, w);
        w->size = (uint64_t)st.st_size;
        w->mtime = (int64_t)st.st_mtime;
        w->mode = st.st_mode;
    }
    if (w->mask & IN_ONESHOT) w->mask = 0;
}

int inotify_init(void) { return inotify_init1(0); }

int inotify_init1(int flags) {
    ml_mfd_t *e;
    if (flags & ~(IN_CLOEXEC | IN_NONBLOCK)) {
        errno = EINVAL;
        return -1;
    }
    e = ml_mfd_alloc(ML_FD_INOTIFY);
    if (!e) return -1;
    e->u.ino.next_wd = 1;
    if (flags & IN_NONBLOCK) e->flags |= O_NONBLOCK;
    if (flags & IN_CLOEXEC) e->flags |= O_CLOEXEC;
    return e->fd;
}

int inotify_add_watch(int fd, const char *path, uint32_t mask) {
    ml_mfd_t *e;
    ml_watch_t *w, *p;
    if (!path || !*path || mask == 0) {
        errno = EINVAL;
        return -1;
    }
    e = ml_mfd_find(fd);
    if (!e || e->kind != ML_FD_INOTIFY) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&e->mtx);
    for (p = e->u.ino.watches; p; p = p->next) {
        if (strcmp(p->path, path) == 0) {
            if (mask & IN_MASK_CREATE) {
                /* Keep the existing mask untouched. */
                pthread_mutex_unlock(&e->mtx);
                return p->wd;
            }
            if (mask & IN_MASK_ADD) p->mask |= mask;
            else p->mask = mask;
            ml_ino_snapshot(p);
            pthread_mutex_unlock(&e->mtx);
            return p->wd;
        }
    }
    w = calloc(1, sizeof(*w));
    if (!w) {
        pthread_mutex_unlock(&e->mtx);
        errno = ENOMEM;
        return -1;
    }
    strncpy(w->path, path, sizeof(w->path) - 1);
    if ((mask & IN_ONLYDIR)) {
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
            free(w);
            pthread_mutex_unlock(&e->mtx);
            errno = ENOTDIR;
            return -1;
        }
    }
    w->wd = e->u.ino.next_wd++;
    w->mask = mask;
    ml_ino_snapshot(w);
    if (w->isdir && w->exists) {
        /* Baseline the child namelist without emitting. */
        DIR *d = opendir(path);
        if (d) {
            struct dirent *de;
            char tmp[64][32];
            int n = 0;
            while ((de = readdir(d)) != 0 && n < 64) {
                if (strcmp(de->d_name, ".") == 0 ||
                    strcmp(de->d_name, "..") == 0)
                    continue;
                strncpy(tmp[n], de->d_name, 31);
                tmp[n][31] = '\0';
                n++;
            }
            closedir(d);
            if (n) {
                w->kids = malloc((size_t)n * 32);
                if (w->kids) {
                    int i;
                    for (i = 0; i < n; i++)
                        memcpy(w->kids + i * 32, tmp[i], 32);
                    w->nkids = (size_t)n;
                }
            }
        }
    }
    w->next = e->u.ino.watches;
    e->u.ino.watches = w;
    pthread_mutex_unlock(&e->mtx);
    return w->wd;
}

int inotify_rm_watch(int fd, int wd) {
    ml_mfd_t *e;
    ml_watch_t **pp;
    e = ml_mfd_find(fd);
    if (!e || e->kind != ML_FD_INOTIFY) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&e->mtx);
    for (pp = &e->u.ino.watches; *pp; pp = &(*pp)->next) {
        if ((*pp)->wd == wd) {
            ml_watch_t *t = *pp;
            *pp = t->next;
            ml_ino_emit(e, wd, IN_IGNORED, 0);
            free(t->kids);
            free(t);
            pthread_mutex_unlock(&e->mtx);
            return 0;
        }
    }
    pthread_mutex_unlock(&e->mtx);
    errno = EINVAL;
    return -1;
}

static ssize_t ml_inotify_read(ml_mfd_t *e, void *buf, size_t n) {
    for (;;) {
        size_t take = 0;
        pthread_mutex_lock(&e->mtx);
        {
            ml_watch_t *w;
            for (w = e->u.ino.watches; w; w = w->next) {
                if (w->mask == 0) continue;
                ml_ino_check(e, w);
            }
        }
        if (e->u.ino.roff < e->u.ino.plen) {
            /* Whole events only; too-small buffer is EINVAL. */
            struct inotify_event *first =
                (struct inotify_event *)(e->u.ino.pending + e->u.ino.roff);
            size_t need =
                sizeof(struct inotify_event) + first->len;
            size_t avail = e->u.ino.plen - e->u.ino.roff;
            if (n < need) {
                pthread_mutex_unlock(&e->mtx);
                errno = EINVAL;
                return -1;
            }
            take = avail > n ? n : avail;
            /* Trim to a whole-event boundary. */
            {
                size_t off = 0;
                while (off < take) {
                    struct inotify_event *ev =
                        (struct inotify_event *)(e->u.ino.pending +
                                                 e->u.ino.roff + off);
                    size_t sz = sizeof(struct inotify_event) + ev->len;
                    if (off + sz > take) break;
                    off += sz;
                }
                take = off;
            }
            memcpy(buf, e->u.ino.pending + e->u.ino.roff, take);
            e->u.ino.roff += take;
            if (e->u.ino.roff == e->u.ino.plen) {
                e->u.ino.roff = e->u.ino.plen = 0;
            }
        }
        pthread_mutex_unlock(&e->mtx);
        if (take > 0) return (ssize_t)take;
        if (ml_nonblock(e)) {
            errno = EAGAIN;
            return -1;
        }
        {
            struct timespec sl = {0, 50000000L};
            nanosleep(&sl, 0);
        }
    }
}


#endif /* LIBC_SYSEVENT_INOTIFY_H */
