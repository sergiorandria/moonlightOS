/*
 * menu_model.h - menu limits, kinds, flags, menu types and label helpers.
 *
 * Verbatim split from menu.h; included only by that header. Not
 * standalone: shares menu types and constants defined in earlier
 * unity headers.
 */
#ifndef GUI_MENU_MODEL_H
#define GUI_MENU_MODEL_H

/* A window owns a fixed, small menu: four bars (File/Edit/Search/Help is the
 * Notepad shape) and at most twelve rows per bar. The server keeps one of
 * these per window; nothing allocates. */
#define MENU_BARS 4
#define MENU_ITEMS 12
#define MENU_LABEL 16 /* bytes, NUL included */

/* Wire kinds. A separator spends one item slot, exactly as a template
 * separator does, so hit-testing and painting can share one row index. */
#define MENU_KIND_BAR 0u
#define MENU_KIND_ITEM 1u
#define MENU_KIND_SEP 2u
#define MENU_KIND_MAX MENU_KIND_SEP

/* Wire flags. A checked item is the template's MF_CHECKED (Word Wrap in
 * Notepad); disabled is MF_GRAYED. */
#define MENU_F_CHECK 0x1u
#define MENU_F_DISABLE 0x2u
#define MENU_F_MAX 0x3u

/* ---- model ------------------------------------------------------------- */

typedef struct
{
    char label[MENU_LABEL];
    uint16_t cmd; /* 0 for a separator or a title */
    uint8_t kind;
    uint8_t flags;
} menu_item_t;

typedef struct
{
    char label[MENU_LABEL];
    uint8_t nitems;
    menu_item_t item[MENU_ITEMS];
} menu_bar_t;

typedef struct
{
    uint8_t nbars;
    menu_bar_t bar[MENU_BARS];
} menu_t;

static inline void menu_init(menu_t *m)
{
    uint32_t b;
    m->nbars = 0u;
    for (b = 0; b < (uint32_t)MENU_BARS; b++) /* bound: MENU_BARS */
    {
        m->bar[b].label[0] = '\0';
        m->bar[b].nitems = 0u;
    }
}

/* Copy at most MENU_LABEL-1 bytes, pad the rest with NUL. A missing label
 * is "". Zeroing the whole buffer matters: menu_label_word() packs all 16
 * bytes, and the tail must be defined. */
static inline void menu_label_copy(char *dst, const char *src)
{
    uint32_t i;
    for (i = 0; i + 1u < (uint32_t)MENU_LABEL; i++) /* bound: MENU_LABEL */
        if (src != 0 && src[i] != '\0')
            dst[i] = src[i];
        else
            break;
    for (; i < (uint32_t)MENU_LABEL; i++) /* bound: MENU_LABEL */
        dst[i] = '\0';
}

#endif /* GUI_MENU_MODEL_H */
