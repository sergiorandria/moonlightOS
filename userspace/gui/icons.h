/* userspace/gui/icons.h - Desktop icon art (S4f).
 *
 * Icons are 32x32 text art: one character per pixel, '.' meaning transparent
 * (the pixel underneath is kept). The art is the single source of truth for
 * both the desktop glyphs and the small 16x16 copies a window uses, so an
 * icon can never look like one thing on the desktop and another in a list.
 *
 * Why text art and not rectangles: a 32px icon needs an outline, two or
 * three shades per face and a 1-2px highlight to read as an object at all.
 * Painting that as nested rectangles is unreadable C and impossible to
 * review; a grid you can look at is the honest representation.
 *
 * tests/test_gui.c pins every row to exactly ICON_ART characters wide and
 * every character to a palette entry, so a typo fails the host suite instead
 * of painting a misaligned icon.
 *
 * Portable C99, stdint.h only, no allocation, no LFB access: the blitters
 * take a caller-owned pixel buffer.
 */
#ifndef GUI_ICONS_H
#define GUI_ICONS_H

#include <stdint.h>

#define ICON_ART 32

/* ---- palette ----------------------------------------------------------- *
 * One byte per pixel indexes this table. The names follow the job the colour
 * does in an XP icon: metal, glass, paper, folder. */
/* clang-format off */
#define ICON_COLORS(X)          \
    X('.', 0x000000u, 1) /* transparent */ \
    X('k', 0x000000u, 0) /* outline black  */ \
    X('d', 0x404040u, 0) /* dark grey      */ \
    X('g', 0x808080u, 0) /* grey           */ \
    X('l', 0xC0C0C0u, 0) /* light metal    */ \
    X('w', 0xE8E8E8u, 0) /* metal gleam    */ \
    X('W', 0xFFFFFFu, 0) /* white          */ \
    X('b', 0x1E52B7u, 0) /* screen blue    */ \
    X('B', 0x3A7BEFu, 0) /* screen light   */ \
    X('n', 0x0A246Au, 0) /* navy           */ \
    X('c', 0x9CC6F0u, 0) /* glass blue     */ \
    X('s', 0xB9C8DCu, 0) /* glass shadow   */ \
    X('y', 0xE8A83Cu, 0) /* folder shade   */ \
    X('Y', 0xFFD15Cu, 0) /* folder body    */ \
    X('p', 0xFFF0B8u, 0) /* folder light   */ \
    X('r', 0xC1352Fu, 0) /* red            */ \
    X('e', 0x2E7B2Eu, 0) /* green LED      */ \
    X('t', 0xE3D5B8u, 0) /* beige case     */ \
    X('h', 0xC9B48Cu, 0) /* beige shade    */
/* clang-format on */

/* Sentinel: "keep the pixel that is already there". */
#define ICON_TRANSPARENT 0xFFFFFFFFu

/* Character -> XRGB, or ICON_TRANSPARENT. Folded by the compiler, so the
 * blitter's inner loop is a switch, not a parse. */

static inline uint32_t icon_color(char c)
{
    switch (c)
    {
#define ICON_CASE(ch, rgb, trans) \
    case ch:                      \
        return (trans) ? ICON_TRANSPARENT : (uint32_t)(rgb);
        ICON_COLORS(ICON_CASE)
#undef ICON_CASE
    default:
        return ICON_TRANSPARENT;
    }
}

/* ---- My Computer: XP's beige CRT, black bezel, blue desktop ------------ *
 * Case, bezel and screen are three separate bands so the monitor reads as
 * an object: a white highlight down the left of the case, a beige body, a
 * dark shade on the right, a black screen bezel, then the blue desktop
 * bright at the top-left and darker below. */
static const char *const icon_mycomputer[ICON_ART] = {
    "................................",
    "................................",
    "..kkkkkkkkkkkkkkkkkkkkkkkkkkkk..",
    "..kwwwwwwwwwwwwwwwwwwwwwwwwwwk..",
    "..kwtkkkkkkkkkkkkkkkkkkkkkkkgk..",
    "..kwtkWWBBBBBBBBBBBBBBBBBBktgk..",
    "..kwtkWWBBBBBBBBBBBBBBBBBBktgk..",
    "..kwtkBBBBBBBBBBBBBBBBBBBBktgk..",
    "..kwtkBBBBBBBBBBBBBBBBBBBBktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkbbbbbbbbbbbbbbbbbbbbktgk..",
    "..kwtkccccccccccccccccccccctgk..",
    "..kwtttttttttttttttttttttttgk...",
    "..kwwtttttttttttttttttttttggk...",
    "..kkkkkkkkkkkkkkkkkkkkkkkkkkk...",
    "............kkhhkk..............",
    "............kwwttk..............",
    "............kwwttk..............",
    "..........kkkkkkkkkkkk..........",
    "..........kwwwwwwwwwtk..........",
    "..........kkkkkkkkkkkk..........",
    "................................",
    "................................",
    "................................",
    "................................",
};

/* ---- Folder: XP's manila folder, tab at the back ----------------------- */
static const char *const icon_folder[ICON_ART] = {
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "..kkkkkkkkkkk...................",
    "..kyyyyyyyyyk...................",
    "..kyYYYYYYYYkkkkkkkkkkkkkkkk....",
    "..kyYYYYYYYkppppppppppppppppk...",
    "..kyYYYYYYYkYppppppppppppppYk...",
    "..kkkkkkkkkkYYYYYYYYYYYYYYYYYk..",
    "..kppppppppYYYYYYYYYYYYYYYYYYk..",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYk..",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kpYYYYYYYYYYYYYYYYYYYYYYYYYyk.",
    "..kppyyyyyyyyyyyyyyyyyyyyyyyyyk.",
    "..kyyyyyyyyyyyyyyyyyyyyyyyyyyyk.",
    "...kkkkkkkkkkkkkkkkkkkkkkkkkkk..",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
};

/* ---- Recycle Bin: empty (glass body, metal lid) ------------------------ */
static const char *const icon_bin[ICON_ART] = {
    "................................",
    "................................",
    "................................",
    "...............kk...............",
    "..............kggk..............",
    "..............kggk..............",
    "..........kkkkkkkkkkkkkk........",
    "..........kwwwwwwwwwwwwk........",
    "..........kllllllllllllk........",
    "..........kkkkkkkkkkkkkk........",
    "........kccccsccccscccck........",
    "........kccccsccccscccck........",
    "........kccccsccccscccck........",
    "........kccccsccccscccck........",
    "........kccccsccccscccck........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    "..........kccsccccscck..........",
    "..........kccsccccscck..........",
    "..........kccsccccscck..........",
    "..........kccsccccscck..........",
    "..........kssssssssssk..........",
    "...........kkkkkkkkkk...........",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
};

/* ---- Recycle Bin: full (a crumpled page sitting on the rim) ------------ */
static const char *const icon_bin_full[ICON_ART] = {
    "................................",
    "..............kkkk..............",
    ".............kWWWWk.............",
    "............kWWWggWk............",
    "...........kWWgggWWWk...........",
    "...........kWggWWWWgWk..........",
    "............kWWgWWgWk...........",
    ".............kWWWWWk............",
    "..........kkkkkkkkkkkkkk........",
    "..........kwwwwwwwwwwwwk........",
    "..........kllllllllllllk........",
    "..........kkkkkkkkkkkkkk........",
    "........kccccsccccscccck........",
    "........kcccWsccccscccck........",
    "........kcccWWccccscccck........",
    "........kccccsccccscccck........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    ".........kcccsccccsccck.........",
    "..........kccsccccscck..........",
    "..........kccsccccscck..........",
    "..........kccsccccscck..........",
    "..........kccsccccscck..........",
    "..........kssssssssssk..........",
    "...........kkkkkkkkkk...........",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
};

/* ---- Text document: white page, folded corner, grey rules -------------- */
static const char *const icon_file[ICON_ART] = {
    "................................",
    "................................",
    "................................",
    "................................",
    "..........kkkkkkkkkkkk..........",
    "..........kWWWWWWWWWlkk.........",
    "..........kWWWWWWWWWWWlk........",
    "..........kWWWWWWWWWWWWlk.......",
    "..........kWWWWWWWWWWWWWlk......",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kWgggggggggggggWk.....",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kWggggggggggggWWk.....",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kWgggggggggggggWk.....",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kWggggggggggWWWWk.....",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kWgggggggggggggWk.....",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kWgggggggggggWWWk.....",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kWgggggggggggggWk.....",
    "..........kWWWWWWWWWWWWWWWk.....",
    "..........kgggggggggggggggk.....",
    "..........kkkkkkkkkkkkkkkkk.....",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
};

/* ---- Hard disk: silver drive body, slot, activity LED ------------------ */
static const char *const icon_drive[ICON_ART] = {
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "......kkkkkkkkkkkkkkkkkkkk......",
    "......kwwwwwwwwwwwwwwwwwwk......",
    "......kllllllllllllllllllk......",
    "......kllllllllllllllllllk......",
    "......kllllllllllllllllllk......",
    "......kllkkkkkkkkkkkkkkllk......",
    "......kllkddddddddddddkllk......",
    "......kllkddddddddddddkllk......",
    "......kllkkkkkkkkkkkkkkllk......",
    "......klllllllllllllllllllk.....",
    "......klllllleelllllllllllk.....",
    "......klllllllllllllllllllk.....",
    "......klllllllllllllllllllk.....",
    "......kgggggggggggggggggggk.....",
    "......kkkkkkkkkkkkkkkkkkkkk.....",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
    "................................",
};

/* ---- shared blitters -------------------------------------------------- */

/* One art pixel at (x,y) in XRGB, or ICON_TRANSPARENT. */
static inline uint32_t icon_art_px(const char *const *art, uint32_t x, uint32_t y)
{
    if (x >= (uint32_t)ICON_ART || y >= (uint32_t)ICON_ART)
        return ICON_TRANSPARENT;
    return icon_color(art[y][x]);
}

/* Copy one art pixel, transparent pixels keeping the destination. `scale`
 * is 1 (full size) or 0 (half): half picks the first non-transparent pixel
 * of the 2x2 block, so a 1px outline survives the reduction instead of
 * vanishing into a 33%-opaque average. */
static inline void icon_put(uint32_t *base, uint32_t stride, uint32_t dx, uint32_t dy,
                            const char *const *art, uint32_t sx, uint32_t sy, int half)
{
    uint32_t c = icon_art_px(art, sx, sy);
    if (c == ICON_TRANSPARENT && half)
    {
        c = icon_art_px(art, sx + 1u, sy);
        if (c == ICON_TRANSPARENT)
            c = icon_art_px(art, sx, sy + 1u);
        if (c == ICON_TRANSPARENT)
            c = icon_art_px(art, sx + 1u, sy + 1u);
    }
    if (c == ICON_TRANSPARENT)
        return;
    base[dy * stride + dx] = 0xFF000000u | c;
}

/* Paint one icon at (x,y). `half` paints the 16x16 copy. */
static inline void icon_blit(uint32_t *base, uint32_t stride, uint32_t x, uint32_t y,
                             const char *const *art, int half)
{
    uint32_t r, c;
    uint32_t n = half ? 16u : (uint32_t)ICON_ART;
    for (r = 0; r < n; r++) /* bound: 32 */
        for (c = 0; c < n; c++) /* bound: 32 */
            icon_put(base, stride, x + c, y + r, art, half ? c * 2u : c, half ? r * 2u : r, half);
}

/* ---- desktop icon cells ------------------------------------------------ *
 * The desktop is one column of cells pinned to the right edge, clear of the
 * console frame and of the brand line. Icon index == app index: the same
 * number names the art, the caption and the window a double-click opens. */
#define ICON_MYCOMPUTER 0
#define ICON_TRASH 1
#define ICON_N 2

#define ICON_CELL_W 96
#define ICON_CELL_H 76
#define ICON_GAP 6
#define ICON_X ((uint32_t)GUI_W - (uint32_t)ICON_CELL_W - 6u)
#define ICON_Y0 36u

#define ICON_GLYPH_TOP 4u
#define ICON_LABEL_TOP 42u
#define ICON_LABEL_INSET 4u

static inline int icon_id_ok(uint32_t i)
{
    return i < (uint32_t)ICON_N;
}

static inline uint32_t icon_x(uint32_t i)
{
    (void)i; /* single column */
    return ICON_X;
}

static inline uint32_t icon_y(uint32_t i)
{
    return ICON_Y0 + i * ((uint32_t)ICON_CELL_H + (uint32_t)ICON_GAP);
}

/* Glyph box: the 32x32 art centred at the top of the cell. */
static inline uint32_t icon_glyph_x(uint32_t i)
{
    return icon_x(i) + ((uint32_t)ICON_CELL_W - (uint32_t)ICON_ART) / 2u;
}

static inline uint32_t icon_glyph_y(uint32_t i)
{
    return icon_y(i) + ICON_GLYPH_TOP;
}

static inline uint32_t icon_label_x(uint32_t i)
{
    return icon_x(i) + ICON_LABEL_INSET;
}

static inline uint32_t icon_label_y(uint32_t i)
{
    return icon_y(i) + ICON_LABEL_TOP;
}

/* Art table for a desktop icon index. */
static inline const char *const *icon_art(uint32_t i)
{
    return (i == (uint32_t)ICON_TRASH) ? icon_bin : icon_mycomputer;
}

/* Index of the icon cell containing (px,py), or -1 for the desktop. */
static inline int icon_hit(uint32_t px, uint32_t py)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)ICON_N; i++) /* bound: ICON_N */
    {
        uint32_t x = icon_x(i), y = icon_y(i);
        if (px >= x && px < x + (uint32_t)ICON_CELL_W && py >= y && py < y + (uint32_t)ICON_CELL_H)
            return (int)i;
    }
    return -1;
}

#endif /* GUI_ICONS_H */
