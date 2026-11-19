/* userspace/gui/menu.h - window menu bars (Win98 non-client menus).
 *
 * Windows 98 builds a menu from an app-owned template (notepad.exe's
 * RT_MENU resource is the reference this model follows) but the menu is
 * NON-CLIENT: USER owns the band, the popups, the highlight and the
 * WM_COMMAND it eventually posts. This header is the same split at the
 * scale this desktop can afford: an app sends compact records that name a
 * title, an item or a separator, and the display server stores, paints and
 * hit-tests them. The app only ever sees the chosen command id.
 *
 * Pure C99, stdint.h only, no allocation, no LFB: tests/test_menu.c pins the
 * wire packing, the geometry and the mnemonics on the host. The text advance
 * is the desktop's own table (text.h + font_ui.h), so a title's width is
 * exactly what the server inks.
 */
#ifndef GUI_MENU_H
#define GUI_MENU_H

#include <stdint.h>

#include "chrome.h"
#include "font_ui.h"
#include "text.h"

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

/* ---- wire record ------------------------------------------------------- *
 * w1 packs the whole record: kind (2 bits), bar (3), item index (5),
 * command id (16) and flags (2). The label rides in w2/w3 as 16 NUL-padded
 * bytes. One record per call keeps every request inside V2_MSG_MAX. */
static inline uint32_t menu_w1(uint32_t kind, uint32_t bar, uint32_t item, uint32_t cmd,
                               uint32_t flags)
{
    return (kind & 0x3u) | ((bar & 0x7u) << 2) | ((item & 0x1Fu) << 5) |
           ((cmd & 0xFFFFu) << 10) | ((flags & 0x3u) << 26);
}

static inline uint32_t menu_w1_kind(uint32_t w1)
{
    return w1 & 0x3u;
}

static inline uint32_t menu_w1_bar(uint32_t w1)
{
    return (w1 >> 2) & 0x7u;
}

static inline uint32_t menu_w1_item(uint32_t w1)
{
    return (w1 >> 5) & 0x1Fu;
}

static inline uint32_t menu_w1_cmd(uint32_t w1)
{
    return (w1 >> 10) & 0xFFFFu;
}

static inline uint32_t menu_w1_flags(uint32_t w1)
{
    return (w1 >> 26) & 0x3u;
}

/* Eight label bytes as one word: half 0 carries bytes 0..7, half 1 the
 * rest. The client packs with this and the server unpacks with it. Copy
 * through a bounded buffer first so a short label never reads past its
 * own NUL ("&File" must yield zero for the second word). */
static inline uint64_t menu_label_word(const char *s, uint32_t half)
{
    uint64_t v = 0;
    char buf[MENU_LABEL];
    uint32_t base = half * 8u, i;

    menu_label_copy(buf, s);
    for (i = 0; i < 8u; i++) /* bound: 8 */
    {
        uint32_t k = base + i;
        v |= (uint64_t)(uint8_t)buf[k] << (8u * i);
    }
    return v;
}

/* Apply one wire record. Returns 0 when accepted, -1 when the indexes are
 * out of range. Records may arrive bar-first (the app's normal order) or
 * item-first: counts grow to cover whatever the record names. */
static inline int menu_store(menu_t *m, uint32_t w1, uint64_t lo, uint64_t hi)
{
    uint32_t kind = menu_w1_kind(w1);
    uint32_t bar = menu_w1_bar(w1);
    uint32_t item = menu_w1_item(w1);
    char label[MENU_LABEL];
    uint32_t i;

    if (kind > (uint32_t)MENU_KIND_MAX || bar >= (uint32_t)MENU_BARS)
        return -1;
    for (i = 0; i < (uint32_t)MENU_LABEL; i++) /* bound: MENU_LABEL */
    {
        uint32_t k = i & 7u;
        uint64_t w = i < 8u ? lo : hi;
        label[i] = (char)((w >> (8u * k)) & 0xFFu);
    }
    label[MENU_LABEL - 1u] = '\0';

    if (kind == (uint32_t)MENU_KIND_BAR)
    {
        menu_label_copy(m->bar[bar].label, label);
        if (m->nbars < bar + 1u)
            m->nbars = (uint8_t)(bar + 1u);
        return 0;
    }
    if (item >= (uint32_t)MENU_ITEMS)
        return -1;
    m->bar[bar].item[item].kind = (uint8_t)kind;
    m->bar[bar].item[item].flags = (uint8_t)(menu_w1_flags(w1) & MENU_F_MAX);
    m->bar[bar].item[item].cmd = (uint16_t)menu_w1_cmd(w1);
    if (kind == (uint32_t)MENU_KIND_SEP)
    {
        m->bar[bar].item[item].label[0] = '\0';
        m->bar[bar].item[item].cmd = 0u;
        m->bar[bar].item[item].flags = 0u;
    }
    else
    {
        menu_label_copy(m->bar[bar].item[item].label, label);
    }
    if (m->bar[bar].nitems < item + 1u)
        m->bar[bar].nitems = (uint8_t)(item + 1u);
    if (m->nbars < bar + 1u)
        m->nbars = (uint8_t)(bar + 1u);
    return 0;
}

/* ---- text and bar geometry -------------------------------------------- */

/* Pixels a label occupies (the '&' is decoration, never ink). */
static inline uint32_t menu_text_w(const char *s)
{
    uint32_t w = 0, i;
    if (s == 0)
        return 0;
    for (i = 0; i + 1u < (uint32_t)MENU_LABEL && s[i] != '\0'; i++) /* bound: MENU_LABEL */
    {
        unsigned idx;
        if (s[i] == '&')
            continue;
        idx = (unsigned)(unsigned char)s[i];
        if (idx >= 128u)
            idx = 0u;
        w += text_adv(s[i], gui_font8x16[idx]);
    }
    return w;
}

static inline uint32_t menu_title_w(const menu_t *m, uint32_t bar)
{
    if (bar >= (uint32_t)MENU_BARS || bar >= (uint32_t)m->nbars)
        return 0u;
    return menu_text_w(m->bar[bar].label) + 2u * (uint32_t)CHROME_MENUBAR_TITLE_PAD;
}

/* Title origin relative to the start of the menu band (window border). */
static inline uint32_t menu_title_x(const menu_t *m, uint32_t bar)
{
    uint32_t x = (uint32_t)CHROME_MENUBAR_PAD, i;
    for (i = 0; i < bar && i < (uint32_t)MENU_BARS; i++) /* bound: MENU_BARS */
        x += menu_title_w(m, i);
    return x;
}

/* Bar under a window-local pointer, or -1. wx/wy are the outer window
 * origin; the band is the CHROME_MENUBAR_H strip under the caption. */
static inline int menu_bar_hit(const menu_t *m, uint32_t wx, uint32_t wy, uint32_t px,
                               uint32_t py)
{
    uint32_t band_y = wy + (uint32_t)CHROME_H;
    uint32_t bx = wx + (uint32_t)CHROME_BORDER;
    uint32_t i;
    if (py < band_y || py >= band_y + (uint32_t)CHROME_MENUBAR_H)
        return -1;
    for (i = 0; i < (uint32_t)m->nbars && i < (uint32_t)MENU_BARS; i++) /* bound: MENU_BARS */
    {
        uint32_t x = bx + menu_title_x(m, i);
        uint32_t w = menu_title_w(m, i);
        if (px >= x && px < x + w)
            return (int)i;
    }
    return -1;
}

/* ---- popup geometry ---------------------------------------------------- *
 * A popup is the classic raised grey panel: 3 px frame, a check/icon gutter,
 * 20 px rows (the 16 px cell plus two pixels either side) and 8 px
 * separators. Width follows the longest label, like a real template. */
#define MENU_POPUP_BORDER 3
#define MENU_POPUP_GUTTER 20
#define MENU_POPUP_PAD_R 12
#define MENU_ITEM_H 20
#define MENU_SEP_H 8
#define MENU_POPUP_MIN_W 120

typedef struct
{
    uint32_t x, y, w, h;
} menu_box_t;

static inline uint32_t menu_item_h(const menu_t *m, uint32_t bar, uint32_t item)
{
    if (bar >= (uint32_t)MENU_BARS || item >= (uint32_t)m->bar[bar].nitems)
        return 0u;
    return m->bar[bar].item[item].kind == (uint8_t)MENU_KIND_SEP ? (uint32_t)MENU_SEP_H
                                                                 : (uint32_t)MENU_ITEM_H;
}

/* Row offset from the top of the popup frame (inside the border). */
static inline uint32_t menu_item_offset(const menu_t *m, uint32_t bar, uint32_t item)
{
    uint32_t y = 0, i;
    for (i = 0; i < item; i++) /* bound: MENU_ITEMS */
        y += menu_item_h(m, bar, i);
    return y;
}

static inline uint32_t menu_popup_h(const menu_t *m, uint32_t bar)
{
    uint32_t h = 2u * (uint32_t)MENU_POPUP_BORDER;
    if (bar >= (uint32_t)MENU_BARS)
        return 0u;
    h += menu_item_offset(m, bar, (uint32_t)m->bar[bar].nitems);
    return h;
}

static inline uint32_t menu_popup_w(const menu_t *m, uint32_t bar)
{
    uint32_t w = 0, i;
    if (bar >= (uint32_t)MENU_BARS)
        return 0u;
    for (i = 0; i < (uint32_t)m->bar[bar].nitems; i++) /* bound: MENU_ITEMS */
    {
        uint32_t tw;
        if (m->bar[bar].item[i].kind == (uint8_t)MENU_KIND_SEP)
            continue;
        tw = menu_text_w(m->bar[bar].item[i].label);
        if (tw > w)
            w = tw;
    }
    w += (uint32_t)MENU_POPUP_GUTTER + (uint32_t)MENU_POPUP_PAD_R +
         2u * (uint32_t)MENU_POPUP_BORDER;
    return w < (uint32_t)MENU_POPUP_MIN_W ? (uint32_t)MENU_POPUP_MIN_W : w;
}

/* Absolute popup rect for a window at (win_x, win_y). It opens under the
 * title and is clamped to the work area; when it does not fit below, it
 * flips above the window, and only then is it pinned inside the frame. */
static inline menu_box_t menu_popup_box(const menu_t *m, uint32_t bar, uint32_t win_x,
                                        uint32_t win_y)
{
    menu_box_t b;
    b.x = win_x + (uint32_t)CHROME_BORDER + menu_title_x(m, bar);
    b.y = win_y + (uint32_t)CHROME_H + (uint32_t)CHROME_MENUBAR_H;
    b.w = menu_popup_w(m, bar);
    b.h = menu_popup_h(m, bar);
    if (b.x + b.w > (uint32_t)GUI_W)
        b.x = b.w < (uint32_t)GUI_W ? (uint32_t)GUI_W - b.w : 0u;
    if (b.y + b.h > (uint32_t)CHROME_WORK_H)
    {
        b.y = win_y >= b.h ? win_y - b.h : 0u;
        if (b.y + b.h > (uint32_t)CHROME_WORK_H)
            b.y = b.h < (uint32_t)CHROME_WORK_H ? (uint32_t)CHROME_WORK_H - b.h : 0u;
    }
    return b;
}

/* Row (item index, separators included) under the pointer, or -1. */
static inline int menu_popup_hit(const menu_t *m, uint32_t bar, const menu_box_t *b,
                                 uint32_t px, uint32_t py)
{
    uint32_t y, i;
    if (bar >= (uint32_t)MENU_BARS)
        return -1;
    if (b == 0 || px < b->x || px >= b->x + b->w || py < b->y || py >= b->y + b->h)
        return -1;
    y = b->y + (uint32_t)MENU_POPUP_BORDER;
    for (i = 0; i < (uint32_t)m->bar[bar].nitems; i++) /* bound: MENU_ITEMS */
    {
        uint32_t h = menu_item_h(m, bar, i);
        if (py < y + h)
            return (int)i;
        y += h;
    }
    return -1;
}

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

#endif /* GUI_MENU_H */
