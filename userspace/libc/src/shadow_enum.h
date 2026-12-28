/*
 * shadow_enum.h - file-backed and fallback enumeration state.
 *
 * Verbatim split from shadow.c; included only by shadow.c in the
 * libc single-TU build. Not standalone: shares fallback rows,
 * parser and enumeration state defined in earlier unity headers.
 */
#ifndef LIBC_SHADOW_ENUM_H
#define LIBC_SHADOW_ENUM_H

static FILE *ml_sh_fp = 0;
static int ml_sh_idx = 0;

void setspent(void) {
    if (ml_sh_fp) fclose(ml_sh_fp);
    ml_sh_fp = fopen("/etc/shadow", "r");
    ml_sh_idx = 0;
}

void endspent(void) {
    if (ml_sh_fp) fclose(ml_sh_fp);
    ml_sh_fp = 0;
    ml_sh_idx = 0;
}

static struct spwd ml_sh_cur;
static char ml_sh_buf[512];

struct spwd *getspent(void) {
    /* No auto-open (mirrors pwdgrp.c): setspent() owns the rewind.
     * Without it, a NULL file yields the fallback rows once. */
    if (ml_sh_fp) {
        if (fgetspent(ml_sh_fp, &ml_sh_cur, ml_sh_buf,
                      sizeof(ml_sh_buf)) == 0)
            return &ml_sh_cur;
        return 0;
    }
    /* Fallback rows, walked once per setspent (index reset there). */
    if (ml_sh_fallback[ml_sh_idx].sp_namp)
        return &ml_sh_fallback[ml_sh_idx++];
    return 0;
}

#endif /* LIBC_SHADOW_ENUM_H */
