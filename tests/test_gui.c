/* tests/test_gui.c - KATs for the GUI geometry headers:
 * rect.h, pci.h, surf.h, chrome.h (Windows 98 skin), cursor.h, wm.h, display.h. */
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
#include "../userspace/gui/explorer.h"
#include "../userspace/gui/font_8x16.h"
#include "../userspace/gui/text.h"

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
    /* pci_cfg_off: PCIe ECAM is bus<<20 | devfn<<12 (one 4KB page per
     * function). QEMU virt puts bochs-display at bus 0, dev 1, fn 0. */
    CHECK(pci_cfg_off(0, 0, 0) == 0u);
    CHECK(pci_cfg_off(0, 1, 0) == PCI_BOCHS_CFG_OFF);
    CHECK(PCI_BOCHS_CFG_OFF == 0x8000u);
    CHECK(pci_cfg_off(0, 31, 7) == 0xFF000u);
    CHECK(pci_cfg_off(1, 0, 0) == 0x100000u);
    CHECK(pci_cfg_off(1, 31, 7) == 0x1FF000u);
    CHECK((pci_cfg_off(0, 17, 5) & 0xFFFu) == 0u); /* function page aligned */
    CHECK(pci_cfg_off(0, 31, 7) < PCI_BUS_STRIDE);
    /* Fail closed: off the bus/device/function rectangle. */
    CHECK(pci_cfg_off(0, 32, 0) == 0xFFFFFFFFu);
    CHECK(pci_cfg_off(0, 0, 8) == 0xFFFFFFFFu);
    CHECK(pci_cfg_off(256, 0, 0) == 0xFFFFFFFFu);
    /* pci_bar_size: all-ones probe decode. Bits [3:0] are the BAR type, not
     * size, so a prefetchable window decodes by clearing them - QEMU's
     * bochs-display LFB really does read back 0xff000008. */
    CHECK(pci_bar_size(0xFF000000u) == 0x1000000u); /* 16M LFB */
    CHECK(pci_bar_size(0xFF000008u) == 0x1000000u); /* ... prefetchable */
    CHECK(pci_bar_size(0xFFFFF000u) == 0x1000u);    /* one VBE page */
    CHECK(pci_bar_size(0xFFFFFFF0u) == 0x10u);      /* minimum memory BAR */
    CHECK(pci_bar_size(0xFFFFFFFFu) == 0u);         /* I/O BAR probe */
    CHECK(pci_bar_size(0xFFFFF001u) == 0u);         /* I/O BAR probe */
    CHECK(pci_bar_size(0xFFFFF7F0u) == 0u);         /* not a power of two */
    CHECK(pci_bar_size(0xFFFFFFF4u) == 0u);         /* 64-bit BAR */
    /* pci_bar_ok: 16M LFB ok, 0 reject, >64M reject, unaligned reject. */
    CHECK(pci_bar_ok(0x40000000u, 0x1000000u));
    CHECK(!pci_bar_ok(0x40000000u, 0));
    CHECK(!pci_bar_ok(0x40000000u, 0x8000000u));
    CHECK(!pci_bar_ok(0x40000001u, 0x1000u));
    /* VBE mode read-back gate + the fixed mode constants. */
    CHECK(PCI_VBE_BAR_OFFSET == 0x500u && PCI_VBE_ID == 0xB0C5u);
    CHECK(PCI_FB_MIN == 800u * 600u * 4u);
    CHECK((PCI_FB_MIN + 4095u) / 4096u == 469u);
    CHECK(pci_vbe_mode_ok(PCI_VBE_ID, 800, 600, 32, PCI_VBE_ENABLE_LFB));
    CHECK(!pci_vbe_mode_ok(0xB0C0u, 800, 600, 32, PCI_VBE_ENABLE_LFB));
    CHECK(!pci_vbe_mode_ok(PCI_VBE_ID, 800, 600, 24, PCI_VBE_ENABLE_LFB));
    CHECK(!pci_vbe_mode_ok(PCI_VBE_ID, 800, 600, 32, 0x01u));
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

    /* ---- Windows 98 chrome metrics ---- */
    CHECK(CHROME_H == 24 && CHROME_BORDER == 3 && CHROME_TASKBAR_H == 30);
    CHECK(CHROME_WORK_H == 570);            /* taskbar band is never window space */
    CHECK(CHROME_BTN == 18 && CHROME_BTN_GAP == 2);
    /* Palette: one flat face, the two relief pairs, navy captions, teal desk.
     * Pinning the values here is what keeps the skin from drifting. */
    CHECK(WIN98_FACE == 0xC0C0C0u);
    CHECK(WIN98_HI == 0xFFFFFFu && WIN98_LT == 0xDFDFDFu);
    CHECK(WIN98_SHADOW == 0x808080u && WIN98_DARK == 0x000000u);
    CHECK(WIN98_TITLE == 0x000080u && WIN98_TITLE_IN == 0x808080u);
    CHECK(WIN98_TITLE_FG == 0xFFFFFFu && WIN98_TITLE_FG_IN == 0xC0C0C0u);
    CHECK(WIN98_CLIENT_BG == 0xFFFFFFu && WIN98_TEXT == 0x000000u);
    CHECK(WIN98_SELECT == 0x000080u && WIN98_SELECT_FG == 0xFFFFFFu);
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
    CHECK(chrome_menu_action(1) == CHROME_MENU_ACT_TRASH);
    CHECK(chrome_menu_action(2) == CHROME_MENU_ACT_RESTART);
    CHECK(chrome_menu_action(3) == CHROME_MENU_ACT_OFF);
    CHECK(chrome_menu_action(4) == 0);
    /* The two app rows carry an icon box; the lifecycle rows never do. */
    CHECK(chrome_menu_is_app(0) && chrome_menu_is_app(1));
    CHECK(!chrome_menu_is_app(2) && !chrome_menu_is_app(3));
    /* Desktop: 98's teal, one flat colour - no wallpaper to sample and no
     * gradient to disagree with a window edge. */
    CHECK(WIN98_DESK_BG == 0x008080u);
    CHECK(WIN98_ICON_TEXT == 0xFFFFFFu && WIN98_ICON_SELECT == 0x000080u);
    /* Icon art: every row is exactly ICON_ART characters and every character
     * maps to a palette entry, so a typo fails here instead of painting a
     * misaligned glyph. '.' is the transparent sentinel. */
    {
        const char *const *arts[6];
        int a, y, x;
        arts[0] = icon_mycomputer;
        arts[1] = icon_folder;
        arts[2] = icon_bin;
        arts[3] = icon_bin_full;
        arts[4] = icon_file;
        arts[5] = icon_drive;
        CHECK(icon_color('.') == ICON_TRANSPARENT);
        CHECK(icon_color('Y') == 0xFFD15Cu);
        CHECK(icon_color('~') == ICON_TRANSPARENT);
        for (a = 0; a < 6; a++)
        {
            for (y = 0; y < ICON_ART; y++)
            {
                CHECK((int)strlen(arts[a][y]) == ICON_ART);
                for (x = 0; x < ICON_ART; x++)
                {
                    char ch = arts[a][y][x];
                    if (ch != '.')
                        CHECK(icon_color(ch) != ICON_TRANSPARENT);
                }
            }
        }
        /* The art is not blank: each icon paints some opaque pixels. */
        for (a = 0; a < 6; a++)
        {
            int opaque = 0;
            for (y = 0; y < ICON_ART; y++)
                for (x = 0; x < ICON_ART; x++)
                    if (arts[a][y][x] != '.')
                        opaque++;
            CHECK(opaque > 60);
        }
    }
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
    CHECK(ICON_N == 2 && icon_id_ok(0) && icon_id_ok(1) && !icon_id_ok(2));
    CHECK(icon_x(0) == 698 && icon_y(0) == 36);
    CHECK(icon_x(1) == icon_x(0) && icon_y(1) == 36 + ICON_CELL_H + ICON_GAP);
    CHECK(icon_x(0) >= 680u);                 /* console frame ends at 680 */
    CHECK(icon_y(0) >= 28u);                  /* below the brand line */
    CHECK(icon_hit(icon_x(0), icon_y(0)) == 0);
    CHECK(icon_hit(icon_x(0) + ICON_CELL_W - 1, icon_y(0) + ICON_CELL_H - 1) == 0);
    CHECK(icon_hit(icon_x(1), icon_y(1)) == 1);
    CHECK(icon_hit(icon_x(0) - 1, icon_y(0)) == -1);
    CHECK(icon_hit(icon_x(0), icon_y(0) - 1) == -1);
    CHECK(icon_hit(10, 10) == -1);
    /* Each cell owns its art and its caption fits beside it. */
    CHECK(icon_art(ICON_MYCOMPUTER) == icon_mycomputer);
    CHECK(icon_art(ICON_TRASH) == icon_bin);
    CHECK(icon_glyph_x(0) + ICON_ART <= icon_x(0) + ICON_CELL_W);
    CHECK(icon_label_x(0) + 11u * 8u <= icon_x(0) + ICON_CELL_W);
    CHECK(icon_label_y(0) + 16u <= icon_y(0) + ICON_CELL_H);
    /* Cell 1 must also stay above the taskbar. */
    CHECK(icon_y(ICON_N - 1) + ICON_CELL_H <= CHROME_WORK_H);
    /* text.h: proportional advances over the real 8x16 font. The widest
     * desktop caption must stay narrower than its run of cells (that is the
     * whole point) without collapsing, and a narrow letter must not be given
     * a whole cell. */
    {
        const char *s = "My Computer";
        uint32_t w = 0, n;
        for (n = 0; s[n] != '\0'; n++)
        {
            uint32_t a = text_adv(s[n], font_8x16[(unsigned char)s[n] & 0x7Fu]);
            CHECK(a >= 1u && a <= TEXT_GLYPH_W);
            w += a;
        }
        CHECK(w < n * TEXT_GLYPH_W);
        CHECK(w > n * TEXT_GLYPH_W * 3u / 4u);
        CHECK(w <= (uint32_t)ICON_CELL_W);
        CHECK(text_adv('i', font_8x16['i']) < text_adv('M', font_8x16['M']));
        CHECK(text_adv(' ', font_8x16[' ']) == TEXT_SPACE_W);
    }
    CHECK(cursor_clamp_x(-3) == 0);
    CHECK(cursor_clamp_x(900) == 799);
    CHECK(cursor_clamp_y(-3) == 0);
    CHECK(cursor_clamp_y(900) == 599);
    printf("PASS: test_gui\n");
    return 0;
}
