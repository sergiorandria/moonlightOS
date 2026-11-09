/* tests/test_gui.c - KATs for the GUI geometry headers:
 * rect.h, pci.h, surf.h, chrome.h (Luna skin), cursor.h, wm.h, display.h. */
#include <stdio.h>
#include <string.h>
#include "../userspace/gui/rect.h"
#include "../userspace/gui/pci.h"
#include "../userspace/gui/surf.h"
#include "../userspace/gui/chrome.h"
#include "../userspace/gui/cursor.h"
#include "../userspace/gui/wm.h"
#include "../userspace/gui/display.h"
#include "../userspace/gui/icons.h"
#include "../userspace/gui/panel.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void) {
    /* rect_off: origin, last pixel, stride. */
    CHECK(rect_off(0, 0) == 0);
    CHECK(rect_off(799, 599) == (599u * 800u + 799u));
    /* fill_ok: in-bounds, edge-exact, zero-size reject, oob reject,
     * wrap-around reject (x+w < x), stride-overflow reject. */
    CHECK(rect_fill_ok(0, 0, 800, 600));
    CHECK(rect_fill_ok(0, 0, 1, 1));
    CHECK(!rect_fill_ok(0, 0, 0, 1));       /* zero width */
    CHECK(!rect_fill_ok(800, 0, 1, 1));     /* x edge */
    CHECK(!rect_fill_ok(0, 600, 1, 1));     /* y edge */
    CHECK(!rect_fill_ok(799, 599, 2, 2));   /* corner overhang */
    CHECK(!rect_fill_ok(0xFFFFFF00u, 0, 0x200u, 1)); /* wrap */
    /* rect_contains: edges, wrap-safe oversized w/h, zero size. */
    CHECK(rect_contains(10, 20, 30, 40, 10, 20));
    CHECK(rect_contains(10, 20, 30, 40, 39, 59));
    CHECK(!rect_contains(10, 20, 30, 40, 40, 59));
    CHECK(!rect_contains(10, 20, 30, 40, 39, 60));
    CHECK(!rect_contains(10, 20, 30, 40, 9, 30));
    CHECK(!rect_contains(10, 20, 0, 40, 10, 20));
    CHECK(!rect_contains(10, 20, 30, 0, 10, 20));
    CHECK(!rect_contains(0xFFFFFFF0u, 0, 0x20u, 10, 5, 5)); /* wraps low side */
    CHECK(rect_contains(0xFFFFFFF0u, 0, 0x20u, 10, 0xFFFFFFF5u, 5));
    /* pci_cfg_off: bus0/dev31/fn7 exact offset. */
    CHECK(pci_cfg_off(0, 31, 7) == (31u * 2048u + 7u * 256u));
    CHECK(pci_cfg_off(1, 0, 0) == (1u * 1048576u));
    /* pci_bar_ok: 16M LFB ok, 0 reject, >64M reject, unaligned reject. */
    CHECK(pci_bar_ok(0x40000000u, 0x1000000u));
    CHECK(!pci_bar_ok(0x40000000u, 0));
    CHECK(!pci_bar_ok(0x40000000u, 0x8000000u));
    CHECK(!pci_bar_ok(0x40000001u, 0x1000u));
    /* surf: stride is SURF_MAX_W, surfaces are 400x300. */
    CHECK(SURF_N == 4 && SURF_MAX_W == 400 && SURF_MAX_H == 300);
    CHECK(surf_id_ok(0) && surf_id_ok(3) && !surf_id_ok(4));
    CHECK(surf_wh_ok((400u << 16) | 300u));
    CHECK(!surf_wh_ok((401u << 16) | 300u));
    CHECK(!surf_wh_ok((400u << 16) | 301u));
    CHECK(!surf_wh_ok((0u << 16) | 10u));   /* zero width */
    /* surf_fill_ok: sid bounds, client-area bounds, wrap. */
    CHECK(surf_fill_ok(0, 400, 300, 0, 0, 400, 300));
    CHECK(surf_fill_ok(2, 300, 200, 10, 10, 100, 50));
    CHECK(!surf_fill_ok(4, 300, 200, 0, 0, 1, 1));
    CHECK(!surf_fill_ok(0, 401, 200, 0, 0, 1, 1));
    CHECK(!surf_fill_ok(0, 300, 301, 0, 0, 1, 1));
    CHECK(!surf_fill_ok(0, 300, 200, 0, 0, 0, 1));   /* zero width */
    CHECK(!surf_fill_ok(0, 300, 200, 300, 0, 1, 1)); /* x edge */
    CHECK(!surf_fill_ok(0, 300, 200, 0, 200, 1, 1)); /* y edge */
    CHECK(!surf_fill_ok(0, 300, 200, 250, 0, 51, 1));/* overhang */
    CHECK(!surf_fill_ok(0, 300, 200, 0xFFFFFF00u, 0, 0x200u, 1)); /* wrap */
    /* surf_px indexes inside surface sid only. */
    CHECK(surf_px(0, 3, 2) == (2u * SURF_MAX_W + 3u));
    CHECK(surf_px(1, 0, 0) == (SURF_BYTES / 4u));

    /* ---- Luna chrome metrics ---- */
    CHECK(CHROME_H == 24 && CHROME_BORDER == 3 && CHROME_TASKBAR_H == 30);
    CHECK(CHROME_WORK_H == 570);            /* taskbar band is never window space */
    CHECK(CHROME_BTN == 18 && CHROME_BTN_GAP == 2);
    /* Rounded caption: rows 0..2 inset by 3, 2 and 1, the rest square. */
    CHECK(chrome_corner_inset(0) == 3 && chrome_corner_inset(1) == 2);
    CHECK(chrome_corner_inset(2) == 1 && chrome_corner_inset(3) == 0);
    CHECK(chrome_corner_inset(CHROME_H - 1) == 0);
    /* Gradient endpoints are exact: t=0 top, t=256 bottom, t=128 midpoint. */
    CHECK(chrome_mix(0x000000u, 0xFFFFFFu, 0) == 0x000000u);
    CHECK(chrome_mix(0x000000u, 0xFFFFFFu, 256) == 0xFFFFFFu);
    CHECK(chrome_mix(0x000000u, 0xFFFFFFu, 128) == 0x7F7F7Fu);
    CHECK(chrome_mix(0x102030u, 0x102030u, 77) == 0x102030u);
    CHECK(chrome_vgrad(0xAABBCCu, 0x112233u, 0, 10) == 0xAABBCCu);
    CHECK(chrome_vgrad(0xAABBCCu, 0x112233u, 10, 10) == 0x112233u);
    /* Title ramp: light top edge, glow row, then top -> bottom. */
    CHECK(chrome_title_row(0, 24, 1) == LUNA_TITLE_EDGE);
    CHECK(chrome_title_row(1, 24, 1) == LUNA_TITLE_GLOW);
    CHECK(chrome_title_row(23, 24, 1) == LUNA_TITLE_BOT);
    CHECK(chrome_title_row(0, 24, 0) == LUNA_TITLE_IN_TOP);
    CHECK(chrome_title_row(23, 24, 0) == LUNA_TITLE_IN_BOT);
    /* Button faces drain toward grey when the window is not active. */
    CHECK(chrome_btn_row(0, 14, 1, 1) == LUNA_BTN_CLOSE_TOP);
    CHECK(chrome_btn_row(0, 14, 1, 0) ==
          chrome_mix(LUNA_BTN_CLOSE_TOP, LUNA_BTN_IN_MIX, 96u));
    CHECK(chrome_btn_row(0, 14, 0, 1) != chrome_btn_row(0, 14, 0, 0));
    /* Frame split: border on the sides/bottom, title on top. */
    CHECK(chrome_client_x(40) == 43);
    CHECK(chrome_client_y(60) == 84);
    CHECK(chrome_client_w(300) == 294);
    CHECK(chrome_client_h(200) == 173);
    /* Control buttons: close is rightmost, minimize to its left. Paint and
     * hit-test go through these two functions, so they must agree. */
    CHECK(chrome_btn_x(100, 300, 0) == 379);
    CHECK(chrome_btn_x(100, 300, 1) == 359);
    CHECK(chrome_btn_y(60) == 63);
    CHECK(chrome_btn_hit(100, 60, 300, 390, 69) == 0);  /* close */
    CHECK(chrome_btn_hit(100, 60, 300, 375, 69) == 1);  /* minimize */
    CHECK(chrome_btn_hit(100, 60, 300, 350, 69) == -1); /* title text */
    CHECK(chrome_btn_hit(100, 60, 300, 390, 62) == -1); /* above the buttons */
    CHECK(chrome_btn_hit(100, 60, 300, 390, 82) == -1); /* below the buttons */
    CHECK(chrome_title_chars(300) == 30);
    CHECK(chrome_title_chars(40) == 0);    /* too narrow for a title */
    /* Taskbar regions. */
    CHECK(!chrome_in_taskbar(569) && chrome_in_taskbar(570) && chrome_in_taskbar(599));
    CHECK(chrome_in_start(2, 580) && chrome_in_start(71, 580) && !chrome_in_start(72, 580) &&
          !chrome_in_start(2, 569));
    CHECK(chrome_taskbtn_x(0) == 76 && chrome_taskbtn_x(1) == 188);
    CHECK(chrome_taskbtn_hit(80, 580) == 0);
    CHECK(chrome_taskbtn_hit(187, 580) == -1); /* gap between buttons */
    CHECK(chrome_taskbtn_hit(200, 580) == 1);
    CHECK(chrome_flag_x(2) == 9 && chrome_start_text_x(2) == 26);
    CHECK(chrome_taskbtn_hit(75, 569) == -1);  /* above the taskbar */
    CHECK(chrome_tray_x() == 724);
    /* The panel is flush with the taskbar (XP's menu touches the bar), so
     * its bottom row is the bar's first row: CHROME_WORK_H - PANEL_H. */
    CHECK(chrome_panel_y() == 378);
    CHECK(chrome_panel_y() + CHROME_PANEL_H == CHROME_WORK_H);
    CHECK(chrome_in_panel(10, 382) && !chrome_in_panel(10, 377));
    /* Start menu rows: four bands inside the panel (programs then the two
     * machine-lifecycle controls), clear of header and footer, hit-testable
     * by the same geometry the painter uses. */
    CHECK(CHROME_MENU_N == 4);
    CHECK(chrome_menu_row_y(0) == 408 && chrome_menu_row_y(1) == 442);
    CHECK(chrome_menu_row_y(2) == 476 && chrome_menu_row_y(3) == 510);
    CHECK(chrome_menu_hit(10, 408) == 0);
    CHECK(chrome_menu_hit(10, 441) == 0);
    CHECK(chrome_menu_hit(10, 442) == 1);
    CHECK(chrome_menu_hit(10, 475) == 1);
    CHECK(chrome_menu_hit(10, 476) == 2);
    CHECK(chrome_menu_hit(10, 509) == 2);
    CHECK(chrome_menu_hit(10, 510) == 3);
    CHECK(chrome_menu_hit(10, 543) == 3);
    CHECK(chrome_menu_hit(10, 407) == -1);  /* header strip */
    CHECK(chrome_menu_hit(10, 544) == -1);  /* below the last row */
    CHECK(chrome_menu_hit(1, 420) == -1);   /* outside the panel */
    CHECK(chrome_menu_hit(300, 420) == -1);
    CHECK(chrome_menu_hit(10, 560) == -1);  /* footer strip */
    CHECK(chrome_menu_row_y(CHROME_MENU_N - 1) + CHROME_MENU_ROW_H + 4 <= chrome_menu_foot_y());
    CHECK(chrome_menu_row_y(0) >= chrome_panel_y() + CHROME_PANEL_HEAD);
    CHECK(2 + CHROME_MENU_TEXT_X + 19 * 8 <= 2 + CHROME_PANEL_W);
    /* Row -> action: the painter's labels and the click handler's effects
     * come from one table, so "Restart" can never power the machine off. */
    CHECK(chrome_menu_action(0) == CHROME_MENU_ACT_COMPUTER);
    CHECK(chrome_menu_action(1) == CHROME_MENU_ACT_HELP);
    CHECK(chrome_menu_action(2) == CHROME_MENU_ACT_RESTART);
    CHECK(chrome_menu_action(3) == CHROME_MENU_ACT_OFF);
    CHECK(chrome_menu_action(4) == 0);
    /* Desktop skins: three modes, exact ramp endpoints, per-skin extras. */
    CHECK(LUNA_WALL_N == 3);
    CHECK(chrome_wall_mode(0) == 0 && chrome_wall_mode(2) == 2 && chrome_wall_mode(3) == 0);
    CHECK(chrome_wall_sky(0, 0, 100) == 0x2E6DB4u);
    CHECK(chrome_wall_sky(0, 99, 100) == 0xB8D6EEu);
    CHECK(chrome_wall_sky(1, 0, 100) == 0x143F86u);
    CHECK(chrome_wall_sky(2, 99, 100) == 0x24375Eu);
    CHECK(chrome_wall_ground(0, 0, 100) == 0x9AC957u);
    CHECK(chrome_wall_rim(0) == 0xB6DE79u && chrome_wall_rim(1) == 0xB6DE79u);
    CHECK(chrome_wall_ground(2, 99, 100) == 0x04070Fu);
    /* Horizon span: the sky ramp's height, and the swatch's sampling base. */
    CHECK(chrome_wall_horizon(0) == 420 && chrome_wall_horizon(1) == 600 &&
          chrome_wall_horizon(2) == 360);
    CHECK(chrome_wall_hill(0) && !chrome_wall_hill(1) && chrome_wall_hill(2));
    CHECK(chrome_wall_text(0) == 0xFFFFFFu && chrome_wall_text(1) == 0xFFFFFFu);
    CHECK(chrome_wall_shadow(0) == 0x1B3F7Au && chrome_wall_shadow(2) == 0x1B3F7Au);
    /* Panel swatches: tile row starts at the client origin, gaps are dead. */
    CHECK(panel_swatch_x(0) == 10 && panel_swatch_x(1) == 62 && panel_swatch_x(2) == 114);
    CHECK(panel_swatch_hit(10, PANEL_SWATCH_Y) == 0);
    CHECK(panel_swatch_hit(53, PANEL_SWATCH_Y + PANEL_SWATCH_H - 1) == 0);
    CHECK(panel_swatch_hit(54, PANEL_SWATCH_Y) == -1);  /* gap */
    CHECK(panel_swatch_hit(62, PANEL_SWATCH_Y + 5) == 1);
    CHECK(panel_swatch_hit(114, PANEL_SWATCH_Y + 5) == 2);
    CHECK(panel_swatch_hit(9, PANEL_SWATCH_Y) == -1);
    CHECK(panel_swatch_hit(157, PANEL_SWATCH_Y) == 2);
    CHECK(panel_swatch_hit(158, PANEL_SWATCH_Y) == -1);
    CHECK(panel_swatch_hit(10, PANEL_SWATCH_Y - 1) == -1);
    CHECK(panel_swatch_hit(10, PANEL_SWATCH_Y + PANEL_SWATCH_H) == -1);
    CHECK(PANEL_MIN_CLIENT_W == 158 && PANEL_MIN_CLIENT_H == 214);
    /* Absolute pointer: 0..32767 maps onto the screen span (0..799 x
     * 0..599), full scale lands on the last pixel, and an over-range
     * report is clamped instead of wrapping. */
    CHECK(cursor_abs_to_px(0, 800) == 0);
    CHECK(cursor_abs_to_px(16384, 800) == 400);
    CHECK(cursor_abs_to_px(CURSOR_ABS_MAX, 800) == 799);
    CHECK(cursor_abs_to_px(CURSOR_ABS_MAX, 600) == 599);
    CHECK(cursor_abs_to_px(CURSOR_ABS_MAX + 500u, 800) == 799);
    CHECK(cursor_abs_to_px(123, 0) == 0);     /* degenerate span is safe */
    /* Taskbar button policy: restore, minimize the active window, raise. */
    CHECK(wm_taskbtn_action(1, 1) == WM_TASK_RESTORE);
    CHECK(wm_taskbtn_action(1, 0) == WM_TASK_MIN);
    CHECK(wm_taskbtn_action(0, 1) == WM_TASK_RESTORE);
    CHECK(wm_taskbtn_action(0, 0) == WM_TASK_RAISE);
    /* wm: outer rect bounds, client-area split, z clamp. */
    CHECK(wm_id_ok(0) && wm_id_ok(3) && !wm_id_ok(4));
    CHECK(wm_place_ok(40, 60, 300, 200));
    CHECK(wm_place_ok(40, 0, 300, 200));    /* desktop starts at the top row */
    CHECK(wm_place_ok(40, 370, 300, 200));  /* bottom edge meets the taskbar */
    CHECK(!wm_place_ok(40, 371, 300, 200)); /* ... but never covers it */
    CHECK(!wm_place_ok(40, 20, WM_MIN_W - 1, 200));
    CHECK(!wm_place_ok(40, 20, WM_MAX_W + 1, 200));
    CHECK(!wm_place_ok(40, 20, 300, WM_MIN_H - 1));
    CHECK(!wm_place_ok(40, 20, 300, WM_MAX_H + 1));
    CHECK(!wm_place_ok(790, 20, 40, 200));  /* off-frame */
    CHECK(wm_client_x(40) == 43);
    CHECK(wm_client_y(60) == 84);
    CHECK(wm_client_w(300) == 294);
    CHECK(wm_client_h(200) == 173);
    CHECK(wm_z_clamp(9) == 3);
    /* Title-bar drag: pointer keeps its grab offset, rect pins at edges. */
    CHECK(wm_drag_x(500, 40, 300) == 460);
    CHECK(wm_drag_x(10, 40, 300) == 0);    /* past the left edge */
    CHECK(wm_drag_x(790, 40, 300) == 500); /* right edge: 800 - w */
    CHECK(wm_drag_y(200, 10, 100) == 190);
    CHECK(wm_drag_y(5, 10, 100) == 0);
    CHECK(wm_drag_y(590, 10, 100) == 470); /* taskbar edge: 570 - h */
    /* display RPC tags and 12-bit colour expansion. */
    CHECK(GUI_RPC_FILL == 6u);
    CHECK(GUI_RPC_WM_CREATE == 7u && GUI_RPC_WM_DESTROY == 8u);
    CHECK(GUI_RPC_COMPOSE == 9u && GUI_RPC_WM_FILL == 10u);
    CHECK(GUI_RPC_WM_TEXT == 11u && GUI_RPC_WM_RAISE == 12u);
    CHECK(GUI_RPC_WM_TITLE == 13u);
    CHECK(GUI_RGB12_EXPAND(GUI_RGB12(15, 0, 0)) == 0x00FF0000u);
    CHECK(GUI_RGB12_EXPAND(GUI_RGB12(0, 15, 15)) == 0x0000FFFFu);
    /* Desktop icon cells: one column clear of the console and the brand. */
    CHECK(ICON_N == 1 && icon_id_ok(0) && !icon_id_ok(1));
    CHECK(icon_x(0) == 698 && icon_y(0) == 36);
    CHECK(icon_x(0) >= 680u);                 /* console frame ends at 680 */
    CHECK(icon_y(0) >= 28u);                  /* below the brand line */
    CHECK(icon_hit(icon_x(0), icon_y(0)) == 0);
    CHECK(icon_hit(icon_x(0) + ICON_CELL_W - 1, icon_y(0) + ICON_CELL_H - 1) == 0);
    CHECK(icon_hit(icon_x(0) - 1, icon_y(0)) == -1);
    CHECK(icon_hit(icon_x(0), icon_y(0) - 1) == -1);
    CHECK(icon_hit(10, 10) == -1);
    /* The caption and the glyph have to fit the cell they are centred in. */
    CHECK(icon_glyph_x(0) + ICON_GLYPH <= icon_x(0) + ICON_CELL_W);
    CHECK(icon_label_x(0) + 11u * 8u <= icon_x(0) + ICON_CELL_W);
    CHECK(icon_label_y(0) + 16u <= icon_y(0) + ICON_CELL_H);
    CHECK(cursor_clamp_x(-3) == 0);
    CHECK(cursor_clamp_x(900) == 799);
    CHECK(cursor_clamp_y(-3) == 0);
    CHECK(cursor_clamp_y(900) == 599);
    printf("PASS: test_gui\n");
    return 0;
}
