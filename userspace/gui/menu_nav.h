/*
 * menu_nav.h - mnemonic matching and selectable-row keyboard navigation.
 *
 * Verbatim split from menu.h; included only by that header. Not
 * standalone: shares menu types and constants defined in earlier
 * unity headers.
 */
#ifndef GUI_MENU_NAV_H
#define GUI_MENU_NAV_H

/* ---- mnemonics and keyboard order ------------------------------------- */

static inline char menu_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

/* 1 when the label marks `ch` as its mnemonic ("&File" -> f/F). */
static inline int menu_mnemonic_is(const char *label, char ch)
{
    uint32_t i;
    if (label == 0)
        return 0;
    for (i = 0; i + 1u < (uint32_t)MENU_LABEL && label[i] != '\0'; i++) /* bound: MENU_LABEL */
        if (label[i] == '&' && label[i + 1u] != '\0' && label[i + 1u] != '&')
            return menu_lower(label[i + 1u]) == menu_lower(ch);
    return 0;
}

static inline int menu_bar_mnemonic(const menu_t *m, char ch)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)m->nbars && i < (uint32_t)MENU_BARS; i++) /* bound: MENU_BARS */
        if (menu_mnemonic_is(m->bar[i].label, ch))
            return (int)i;
    return -1;
}

/* A row that can be chosen: an item that is not a separator or disabled. */
static inline int menu_item_selectable(const menu_t *m, uint32_t bar, uint32_t item)
{
    if (bar >= (uint32_t)MENU_BARS || item >= (uint32_t)m->bar[bar].nitems)
        return 0;
    return m->bar[bar].item[item].kind == (uint8_t)MENU_KIND_ITEM &&
           (m->bar[bar].item[item].flags & MENU_F_DISABLE) == 0u;
}

static inline int menu_item_mnemonic(const menu_t *m, uint32_t bar, char ch)
{
    uint32_t i;
    if (bar >= (uint32_t)MENU_BARS)
        return -1;
    for (i = 0; i < (uint32_t)m->bar[bar].nitems; i++) /* bound: MENU_ITEMS */
        if (menu_item_selectable(m, bar, i) && menu_mnemonic_is(m->bar[bar].item[i].label, ch))
            return (int)i;
    return -1;
}

/* First selectable row, or -1 when every row is a separator/disabled. */
static inline int menu_item_first(const menu_t *m, uint32_t bar)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)MENU_ITEMS; i++) /* bound: MENU_ITEMS */
        if (menu_item_selectable(m, bar, i))
            return (int)i;
    return -1;
}

/* Walk selectable rows with wrap-around; dir is +1 (down) or -1 (up). */
static inline int menu_item_next(const menu_t *m, uint32_t bar, int from, int dir)
{
    uint32_t n, step;
    int i;
    if (bar >= (uint32_t)MENU_BARS)
        return -1;
    n = (uint32_t)m->bar[bar].nitems;
    if (n == 0u)
        return -1;
    if (from < 0)
        return menu_item_first(m, bar);
    i = from;
    for (step = 0; step < n; step++) /* bound: MENU_ITEMS */
    {
        i = (i + (dir >= 0 ? 1 : (int)n - 1)) % (int)n;
        if (menu_item_selectable(m, bar, (uint32_t)i))
            return i;
    }
    return -1;
}

#endif /* GUI_MENU_NAV_H */
