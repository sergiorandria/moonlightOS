/* userspace/gui/chrome.h - XP "Luna" chrome: palette, gradients, geometry.
 *
 * Server-only paint math. The compositor draws every title bar, frame,
 * control button and taskbar element; clients can only paint their client
 * surface (surf.h), so the chrome band is trusted by construction.
 *
 * One home for the skin: the palette, the gradient ramps and the button
 * rectangles all live here, so the code that PAINTS a control and the code
 * that hit-tests it read the same numbers. A button that moves is a change
 * to chrome_btn_x(), not two edits that can disagree.
 *
 * Portable C99, stdint.h only, no allocation, no LFB: tests/test_gui.c
 * checks the ramps and the geometry on the host.
 */
#ifndef GUI_CHROME_H
#define GUI_CHROME_H

#include <stdint.h>
#include "rect.h"

/* ---- metrics ----------------------------------------------------------- *
 * First-version XP (Luna) at 96 dpi: a 25px title bar over a 3px frame, a
 * 30px taskbar and 21px caption buttons, scaled here to what an 8x16 cell
 * font can centre cleanly. The title bar keeps 4px above and below a 16px
 * glyph row, so the caption is vertically centred instead of top-aligned. */
#define CHROME_H 24          /* title bar height */
#define CHROME_BORDER 3      /* frame thickness (left, right, bottom) */
#define CHROME_TASKBAR_H 30  /* Luna taskbar band at the bottom */
/* Work area: everything a window may occupy. The taskbar is server chrome,
 * so no window and no desktop icon can be placed under it. */
#define CHROME_WORK_H (GUI_H - CHROME_TASKBAR_H)

#define CHROME_BTN 18        /* control button side */
#define CHROME_BTN_GAP 2
#define CHROME_BTN_CLOSE 0   /* rightmost */
#define CHROME_BTN_MIN 1
#define CHROME_BTN_COUNT 2
/* Top corner radius: the first CHROME_CORNER rows are inset by
 * chrome_corner_inset(), so the pixel under the curve (wallpaper, or the
 * window below) stays visible. XP's caption bar is rounded at the top and
 * square at the bottom. */
#define CHROME_CORNER 3
#define CHROME_TITLE_INSET 6 /* left padding between frame and caption text */

#define CHROME_START_W 70
#define CHROME_TASKBTN_W 110
#define CHROME_TASKBTN_GAP 2
#define CHROME_TASKBTN_MAX 4
#define CHROME_TRAY_W 76

#define CHROME_PANEL_W 200
#define CHROME_PANEL_H 192
#define CHROME_PANEL_HEAD 24
/* Start menu rows: XP's white body above a blue footer strip. Row i is a
 * full-width band; paint and hit-test both go through chrome_menu_row_y().
 * The last two rows are XP's machine-lifecycle controls: a desktop user has
 * no other way to reach power, and the shell stays the only thread allowed
 * to issue it (chrome_menu_action() is what turns a row into a request). */
#define CHROME_MENU_N 4
#define CHROME_MENU_ACT_COMPUTER 1u /* open My Computer */
#define CHROME_MENU_ACT_HELP 2u     /* open Help and Support */
#define CHROME_MENU_ACT_RESTART 3u  /* reboot the machine */
#define CHROME_MENU_ACT_OFF 4u      /* power the machine off */
#define CHROME_MENU_TOP (CHROME_PANEL_HEAD + 6)
#define CHROME_MENU_ROW_H 34
#define CHROME_MENU_GLYPH 20
#define CHROME_MENU_GLYPH_X 8
#define CHROME_MENU_TEXT_X 34
#define CHROME_MENU_FOOT_H 22

/* ---- Luna palette (0xRRGGBB) ------------------------------------------ */
#define LUNA_TITLE_EDGE 0xA9C8FFu   /* 1px light top edge of an active bar */
#define LUNA_TITLE_GLOW 0x4E9BFFu
#define LUNA_TITLE_TOP 0x2E8BFFu    /* Luna's caption is light at the top */
#define LUNA_TITLE_MID 0x0E6CF6u
#define LUNA_TITLE_BOT 0x0356D8u
#define LUNA_TITLE_IN_TOP 0x6E86C0u /* inactive bar: flatter, greyer */
#define LUNA_TITLE_IN_BOT 0x8FA6D2u
#define LUNA_TITLE_FG 0xFFFFFFu
#define LUNA_TITLE_FG_IN 0xFFFFFFu

#define LUNA_FRAME 0x0831D9u
#define LUNA_FRAME_IN 0x8CA9DEu
/* 1px outline just outside the frame: without it a window's blue border
 * bleeds into a blue wallpaper, and XP always separates the two. */
#define LUNA_OUTLINE 0x0842C6u
#define LUNA_OUTLINE_IN 0x9DB4DCu
/* 1px bevel between the frame and the client surface, and the 1px line
 * that closes the caption bar (XP's darker title border). */
#define LUNA_CLIENT_EDGE 0x4A8BEFu
#define LUNA_TITLE_SEP 0x0A3FB0u

#define LUNA_BTN_CLOSE_TOP 0xE8A08Cu
#define LUNA_BTN_CLOSE_BOT 0xC1352Fu
#define LUNA_BTN_TOP 0x3A8EF5u
#define LUNA_BTN_BOT 0x1B5FD0u
#define LUNA_BTN_EDGE 0x0843B0u
/* An inactive window keeps its button shape but drains the colour.
 * chrome_btn_row() mixes toward this, so a muted bar still reads Luna. */
#define LUNA_BTN_IN_MIX 0x8E9AB0u

#define LUNA_TASKBAR_TOP 0x245EDBu
#define LUNA_TASKBAR_BOT 0x1941A5u
#define LUNA_TASKBAR_EDGE 0x5B8CE6u
#define LUNA_TASKBAR_SHADOW 0x0F2E77u
#define LUNA_TASKBAR_FG 0xFFFFFFu
#define LUNA_TASKBTN_TOP 0x3A6FD8u
#define LUNA_TASKBTN_BOT 0x2A57B8u
#define LUNA_TASKBTN_ACTIVE 0x13408Fu /* pressed: well below the bar ramp */
#define LUNA_TASKBTN_EDGE 0x6C9CEEu
#define LUNA_START_TOP 0x63BB5Au
#define LUNA_START_BOT 0x2E7B2Eu
#define LUNA_START_EDGE 0x8FD28Fu
#define LUNA_START_SHADOW 0x1B4E17u /* 1px text shadow under "start" */
#define LUNA_TRAY_TOP 0x1C84DEu
#define LUNA_TRAY_BOT 0x0F5FB0u
#define LUNA_PANEL_TOP 0x1B6FE0u
#define LUNA_PANEL_BOT 0x0A4FBFu
#define LUNA_PANEL_BODY 0xFFFFFFu
#define LUNA_PANEL_TEXT 0x102A55u
#define LUNA_PANEL_RULE 0xC6D6F0u
#define LUNA_MENU_HOT 0x2A6FE0u /* hovered/selected row: XP selection blue */
#define LUNA_MENU_HOT_EDGE 0x0A4FBFu

/* ---- desktop wallpapers ------------------------------------------------ *
 * Three skins the server can paint: the Bliss-style horizon, XP's flat blue
 * gradient and a dark night sky. The swatch previews in My Computer and the
 * desktop itself read the same ramps, so the tile always predicts the
 * result. Mode numbers are the order of the swatches. */
#define LUNA_WALL_N 3

/* Start-button flag: four XP-ish tiles, drawn as 5x5 squares. */
#define LUNA_FLAG_RED 0xE04A3Fu
#define LUNA_FLAG_GREEN 0x4CA64Cu
#define LUNA_FLAG_BLUE 0x3B6FE0u
#define LUNA_FLAG_YELLOW 0xF2C14Eu

/* ---- gradients --------------------------------------------------------- */

/* Linear blend, t = 0 -> a, t = 256 -> b. Components are widened to int so
 * a dark-to-light ramp cannot wrap. */
static inline uint32_t chrome_mix(uint32_t a, uint32_t b, uint32_t t)
{
    int32_t ar = (int32_t)((a >> 16) & 0xFFu), ag = (int32_t)((a >> 8) & 0xFFu), ab = (int32_t)(a & 0xFFu);
    int32_t br = (int32_t)((b >> 16) & 0xFFu), bg = (int32_t)((b >> 8) & 0xFFu), bb = (int32_t)(b & 0xFFu);
    uint32_t r = (uint32_t)(ar + (((br - ar) * (int32_t)t) >> 8));
    uint32_t g = (uint32_t)(ag + (((bg - ag) * (int32_t)t) >> 8));
    uint32_t bl = (uint32_t)(ab + (((bb - ab) * (int32_t)t) >> 8));
    return (r << 16) | (g << 8) | bl;
}

/* Two-stop ramp over the h rows 0..h-1: row 0 is exactly `top` and the
 * last row is exactly `bot`, so a band's bottom edge is the colour the
 * design names rather than one step short of it. */
static inline uint32_t chrome_vgrad(uint32_t top, uint32_t bot, uint32_t row, uint32_t h)
{
    uint32_t t;
    if (h <= 1u)
        return top;
    t = (row * 256u) / (h - 1u);
    if (t > 256u)
        t = 256u;
    return chrome_mix(top, bot, t);
}

/* Active Luna title bar: one light scanline, one glow scanline, then the
 * top -> mid -> bottom ramp. Inactive bars are a flat two-stop ramp. */
static inline uint32_t chrome_title_row(uint32_t row, uint32_t h, int active)
{
    uint32_t t;
    if (!active)
        return chrome_vgrad(LUNA_TITLE_IN_TOP, LUNA_TITLE_IN_BOT, row, h);
    if (row == 0u)
        return LUNA_TITLE_EDGE;
    if (row == 1u)
        return LUNA_TITLE_GLOW;
    if (h <= 3u)
        return LUNA_TITLE_BOT;
    t = ((row - 2u) * 256u) / (h - 3u);
    if (t < 128u)
        return chrome_mix(LUNA_TITLE_TOP, LUNA_TITLE_MID, t * 2u);
    return chrome_mix(LUNA_TITLE_MID, LUNA_TITLE_BOT, (t - 128u) * 2u);
}

/* Sky/ground ramps per wallpaper. Mode 1 has no horizon: sky fills the
 * whole frame, so the ground colour is never read. */
static inline uint32_t chrome_wall_mode(uint32_t mode)
{
    return mode < (uint32_t)LUNA_WALL_N ? mode : 0u;
}

/* Row at which the sky ramp reaches its horizon colour. Bliss darkens into
 * the horizon line rather than running the full 600 rows, so the hill has
 * a visible sky band above it instead of a near-uniform wash. A miniature
 * (the panel swatch) can sample the same ramps by scaling its row into
 * this span, which keeps the tile a true preview. */
static inline uint32_t chrome_wall_horizon(uint32_t mode)
{
    switch (chrome_wall_mode(mode))
    {
    case 1u:
        return 600u;
    case 2u:
        return 360u;
    default:
        return 420u;
    }
}

static inline uint32_t chrome_wall_sky(uint32_t mode, uint32_t row, uint32_t h)
{
    switch (chrome_wall_mode(mode))
    {
    case 1u:
        return chrome_vgrad(0x143F86u, 0x9CC6F0u, row, h);
    case 2u:
        return chrome_vgrad(0x0B1630u, 0x24375Eu, row, h);
    default:
        return chrome_vgrad(0x2E6DB4u, 0xB8D6EEu, row, h);
    }
}

/* Ground ramp: sunlit at the horizon, shading to the bottom edge. The row
 * passed in is the distance BELOW the hill crest at that column (depth), not
 * an absolute screen row: shading by depth is what makes one crest read as
 * a rounded meadow instead of a flat band of green. */
static inline uint32_t chrome_wall_ground(uint32_t mode, uint32_t row, uint32_t h)
{
    if (chrome_wall_mode(mode) == 2u)
        return chrome_vgrad(0x0A1226u, 0x04070Fu, row, h);
    return chrome_vgrad(0x9AC957u, 0x2A5A14u, row, h);
}

/* Sunlit rim: the first two rows under a crest catch the light, which is the
 * single strongest cue that the meadow is a lit 3-D surface. */
static inline uint32_t chrome_wall_rim(uint32_t mode)
{
    return chrome_wall_mode(mode) == 2u ? 0x1A2440u : 0xB6DE79u;
}

/* 1 when the skin draws a hill silhouette over the sky. */
static inline int chrome_wall_hill(uint32_t mode)
{
    return chrome_wall_mode(mode) != 1u;
}

/* Brand/caption colour that stays legible on the skin. The Bliss sky is
 * already a mid blue, so the brand is white there (the painter adds a dark
 * shadow); the dark skins take the same near-white. */
static inline uint32_t chrome_wall_text(uint32_t mode)
{
    (void)mode;
    return 0xFFFFFFu;
}

/* Shadow drawn one pixel behind wallpaper text so white stays readable on
 * the light end of the sky ramp. */
static inline uint32_t chrome_wall_shadow(uint32_t mode)
{
    (void)mode;
    return 0x1B3F7Au;
}

static inline uint32_t chrome_taskbar_row(uint32_t row, uint32_t h)
{
    return chrome_vgrad(LUNA_TASKBAR_TOP, LUNA_TASKBAR_BOT, row, h);
}

static inline uint32_t chrome_tray_row(uint32_t row, uint32_t h)
{
    return chrome_vgrad(LUNA_TRAY_TOP, LUNA_TRAY_BOT, row, h);
}

static inline uint32_t chrome_start_row(uint32_t row, uint32_t h)
{
    return chrome_vgrad(LUNA_START_TOP, LUNA_START_BOT, row, h);
}

/* Button face ramp. `active` selects the window's own state: an inactive
 * caption keeps the same geometry but the face is mixed toward grey. */
static inline uint32_t chrome_btn_row(uint32_t row, uint32_t h, int is_close, int active)
{
    uint32_t c = is_close ? chrome_vgrad(LUNA_BTN_CLOSE_TOP, LUNA_BTN_CLOSE_BOT, row, h)
                          : chrome_vgrad(LUNA_BTN_TOP, LUNA_BTN_BOT, row, h);
    if (!active)
        c = chrome_mix(c, LUNA_BTN_IN_MIX, 96u);
    return c;
}

/* Optical centring of chrome text. The 8x16 cell carries its ink in rows
 * 2..10 (ascender to baseline) and leaves rows 11..15 empty, so a cell
 * that is merely centred in a band leaves the glyphs about 2px high. This
 * returns the cell origin that centres the INK, which is what the eye
 * reads: the caption, task buttons and menu rows all use it. */
static inline uint32_t chrome_text_y(uint32_t band_h, uint32_t font_h)
{
    uint32_t y = (band_h - font_h) / 2u;
    return y + 2u;
}

/* Rounded top corner: row 0 is inset by CHROME_CORNER pixels, row 1 by
 * CHROME_CORNER-1, the rest by none. Painting a caption row with this
 * inset leaves the pixels under the curve untouched, which is exactly how
 * XP's corner reveal works when a window sits over another one. */
static inline uint32_t chrome_corner_inset(uint32_t row)
{
    if (row >= (uint32_t)CHROME_CORNER)
        return 0u;
    return (uint32_t)CHROME_CORNER - row;
}

/* Start-menu row -> action. Paint, hit-test and the click handler all read
 * this one table, so a row can never be labelled "Restart" and do something
 * else. */
static inline uint32_t chrome_menu_action(uint32_t i)
{
    switch (i)
    {
    case 0u:
        return CHROME_MENU_ACT_COMPUTER;
    case 1u:
        return CHROME_MENU_ACT_HELP;
    case 2u:
        return CHROME_MENU_ACT_RESTART;
    case 3u:
        return CHROME_MENU_ACT_OFF;
    default:
        return 0u;
    }
}

/* ---- frame geometry ---------------------------------------------------- */

/* Outer rect = border + title + client. The title bar spans the full
 * width; the side and bottom borders sit below it. */
static inline uint32_t chrome_client_x(uint32_t x)
{
    return x + CHROME_BORDER;
}

static inline uint32_t chrome_client_y(uint32_t y)
{
    return y + (uint32_t)CHROME_H;
}

static inline uint32_t chrome_client_w(uint32_t w)
{
    return w - 2u * (uint32_t)CHROME_BORDER;
}

static inline uint32_t chrome_client_h(uint32_t h)
{
    return h - (uint32_t)CHROME_H - (uint32_t)CHROME_BORDER;
}

/* ---- control buttons --------------------------------------------------- */

/* index 0 is the rightmost button (close), 1 the one to its left. */
static inline uint32_t chrome_btn_x(uint32_t wx, uint32_t ww, uint32_t index)
{
    return wx + ww - (uint32_t)CHROME_BORDER - (uint32_t)CHROME_BTN -
           index * ((uint32_t)CHROME_BTN + (uint32_t)CHROME_BTN_GAP);
}

static inline uint32_t chrome_btn_y(uint32_t wy)
{
    return wy + ((uint32_t)CHROME_H - (uint32_t)CHROME_BTN) / 2u;
}

/* Which control button (CHROME_BTN_CLOSE / CHROME_BTN_MIN) contains the
 * pointer, or -1. Paint and input share this, so a button cannot be drawn
 * one place and clicked in another. */
static inline int chrome_btn_hit(uint32_t wx, uint32_t wy, uint32_t ww, uint32_t px, uint32_t py)
{
    uint32_t by = chrome_btn_y(wy);
    uint32_t i;
    if (ww < (uint32_t)CHROME_BORDER + (uint32_t)CHROME_BTN)
        return -1;
    if (py < by || py >= by + (uint32_t)CHROME_BTN)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_BTN_COUNT; i++)
    {
        uint32_t bx = chrome_btn_x(wx, ww, i);
        if (px >= bx && px < bx + (uint32_t)CHROME_BTN)
            return (int)i;
    }
    return -1;
}

/* Title glyphs that fit beside the control buttons. */
static inline uint32_t chrome_title_chars(uint32_t ww)
{
    uint32_t used = (uint32_t)CHROME_BORDER;
    used += (uint32_t)CHROME_BTN_COUNT * ((uint32_t)CHROME_BTN + (uint32_t)CHROME_BTN_GAP);
    used += 12u; /* left padding, gap to the buttons, one bold column */
    if (ww <= used)
        return 0u;
    return (ww - used) / 8u;
}

/* ---- taskbar geometry -------------------------------------------------- */

static inline int chrome_in_taskbar(uint32_t py)
{
    return py >= (uint32_t)CHROME_WORK_H;
}

static inline int chrome_in_start(uint32_t px, uint32_t py)
{
    if (!chrome_in_taskbar(py))
        return 0;
    return px >= 2u && px < 2u + (uint32_t)CHROME_START_W;
}

/* Button i of the taskbar's window strip. */
static inline uint32_t chrome_taskbtn_x(uint32_t index)
{
    return 2u + (uint32_t)CHROME_START_W + 4u + index * ((uint32_t)CHROME_TASKBTN_W + (uint32_t)CHROME_TASKBTN_GAP);
}

/* Start button contents: flag block then label, both derived from the
 * button so widening it moves them together. */
static inline uint32_t chrome_flag_x(uint32_t sx)
{
    return sx + 7u;
}

static inline uint32_t chrome_start_text_x(uint32_t sx)
{
    return sx + 24u;
}

/* Index of the task button containing px, or -1 (the caller bounds it by
 * the number of open windows). */
static inline int chrome_taskbtn_hit(uint32_t px, uint32_t py)
{
    uint32_t i;
    if (!chrome_in_taskbar(py))
        return -1;
    if (2u + (uint32_t)CHROME_START_W > px)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_TASKBTN_MAX; i++)
    {
        uint32_t bx = chrome_taskbtn_x(i);
        if (px >= bx && px < bx + (uint32_t)CHROME_TASKBTN_W)
            return (int)i;
    }
    return -1;
}

static inline uint32_t chrome_tray_x(void)
{
    return (uint32_t)GUI_W - (uint32_t)CHROME_TRAY_W;
}

/* Start panel sits on the taskbar's left edge, flush with it: XP's menu and
 * the bar read as one piece, so a gap here would look like a floating panel. */
static inline uint32_t chrome_panel_y(void)
{
    return (uint32_t)CHROME_WORK_H - (uint32_t)CHROME_PANEL_H;
}

static inline int chrome_in_panel(uint32_t px, uint32_t py)
{
    return px >= 2u && px < 2u + (uint32_t)CHROME_PANEL_W && py >= chrome_panel_y() &&
           py < chrome_panel_y() + (uint32_t)CHROME_PANEL_H;
}

/* Top row of menu entry i in screen space. */
static inline uint32_t chrome_menu_row_y(uint32_t i)
{
    return chrome_panel_y() + (uint32_t)CHROME_MENU_TOP + i * (uint32_t)CHROME_MENU_ROW_H;
}

static inline uint32_t chrome_menu_foot_y(void)
{
    return chrome_panel_y() + (uint32_t)CHROME_PANEL_H - (uint32_t)CHROME_MENU_FOOT_H;
}

/* Menu entry under the pointer, 0..CHROME_MENU_N-1, or -1. A pointer in
 * the header, the gaps or the footer is over no entry, so a click there
 * only dismisses the menu. */
static inline int chrome_menu_hit(uint32_t px, uint32_t py)
{
    uint32_t i;
    if (!chrome_in_panel(px, py))
        return -1;
    if (px < 2u + 4u || px >= 2u + (uint32_t)CHROME_PANEL_W - 4u)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_MENU_N; i++) /* bound: CHROME_MENU_N */
    {
        uint32_t y = chrome_menu_row_y(i);
        if (py >= y && py < y + (uint32_t)CHROME_MENU_ROW_H)
            return (int)i;
    }
    return -1;
}

#endif /* GUI_CHROME_H */
