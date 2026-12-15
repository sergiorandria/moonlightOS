/* tests/test_gui.c - KATs for the GUI geometry headers:
 * rect.h, pci.h, surf.h, chrome.h (Windows 98 skin), cursor.h, wm.h, display.h. */
#include <stdio.h>
#include <string.h>
#include "../userspace/gui/rect.h"
#include "../userspace/gui/pci.h"
#include "../userspace/gui/surf.h"
#include "../userspace/gui/chrome.h"
#include "../userspace/gui/chrome_win.h"
#include "../userspace/gui/readback.h"
#include "../userspace/gui/cursor.h"
#include "../userspace/gui/wm.h"
#include "../userspace/gui/display.h"
#include "../userspace/gui/icons.h"
#include "../userspace/gui/explorer.h"
#include "../userspace/gui/editor.h"
#include "../userspace/gui/font_8x16.h"
#include "../userspace/gui/font_ui.h"
#include "../userspace/gui/text.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

/* Fake chrome-win registry entries for the pick tests: three modals, open
 * state driven by flags the test flips. */
static int cw_open_flags[3];
static int cw_open0(void) { return cw_open_flags[0]; }
static int cw_open1(void) { return cw_open_flags[1]; }
static int cw_open2(void) { return cw_open_flags[2]; }
static const chrome_win_t cw_fake[] = {
    {"under-a", cw_open0, 0, 0, 0, 0},
    {"over", cw_open1, 0, 0, 0, 1},
    {"under-b", cw_open2, 0, 0, 0, 0},
};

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
    /* surf pool (S4h): client surfaces are allocated on demand from three
     * VA segments above the terminal surface; a surface's stride is its
     * own client width, and free runs coalesce for later windows. */
    CHECK(SURF_N == 10 && SURF_MAX_W == 800 && SURF_MAX_H == 570);
    CHECK(surf_id_ok(0) && surf_id_ok(3) && surf_id_ok(9) && !surf_id_ok(10));
    CHECK(SURF_TMP_ID == SURF_N && surf_alloc_id_ok(SURF_TMP_ID) &&
          !surf_alloc_id_ok(SURF_TMP_ID + 1u));
    CHECK(SURF_SEG0_BYTES == 0x420000u && SURF_SEG1_BYTES == 0x100000u &&
          SURF_SEG2_BYTES == 0x1FF000u);
    CHECK(SURF_ARENA_BYTES == SURF_SEG0_BYTES + SURF_SEG1_BYTES + SURF_SEG2_BYTES);
    CHECK(surf_wh_ok((800u << 16) | 570u));
    CHECK(!surf_wh_ok((801u << 16) | 570u));
    CHECK(!surf_wh_ok((800u << 16) | 571u));
    CHECK(!surf_wh_ok((0u << 16) | 10u));   /* zero width */
    {
        surf_pool_t pool;
        surf_pool_init(&pool);
        CHECK(pool.n == 3); /* one free block per segment */
        CHECK(surf_pool_va(&pool, 0) == 0u && !surf_pool_live(&pool, 0));
        CHECK(surf_pool_alloc(&pool, 0, 400, 300) == 0);
        CHECK(surf_pool_live(&pool, 0));
        CHECK(surf_pool_stride(&pool, 0) == 400 && surf_pool_w(&pool, 0) == 400 &&
              surf_pool_h(&pool, 0) == 300);
        CHECK(surf_pool_va(&pool, 0) == (uint32_t)SURF_SEG0_VA);
        CHECK(surf_pool_alloc(&pool, 0, 10, 10) != 0);    /* id busy */
        CHECK(surf_pool_alloc(&pool, 4, 240, 200) == 0);
        CHECK(surf_pool_stride(&pool, 4) == 240 && surf_pool_h(&pool, 4) == 200);
        /* First fit: the second surface follows the first in segment 0. */
        CHECK(surf_pool_va(&pool, 4) == (uint32_t)SURF_SEG0_VA + 400u * 300u * 4u);
        CHECK(surf_pool_alloc(&pool, SURF_TMP_ID + 1u, 1, 1) != 0); /* id out of range */
        /* The temp slot (resize preserve stash) allocs, is found, and
         * frees/coalesces like any other block. */
        CHECK(surf_pool_alloc(&pool, SURF_TMP_ID, 400, 300) == 0);
        CHECK(surf_pool_live(&pool, SURF_TMP_ID));
        CHECK(surf_pool_stride(&pool, SURF_TMP_ID) == 400);
        CHECK(surf_pool_alloc(&pool, SURF_TMP_ID, 10, 10) != 0); /* temp busy */
        surf_pool_free(&pool, SURF_TMP_ID);
        CHECK(!surf_pool_live(&pool, SURF_TMP_ID));
        /* Console slot (9) is a real surface now. */
        CHECK(surf_pool_alloc(&pool, 9, 640, 400) == 0);
        CHECK(surf_pool_live(&pool, 9) && surf_pool_stride(&pool, 9) == 640);
        surf_pool_free(&pool, 9);
        CHECK(surf_pool_alloc(&pool, 1, 0, 10) != 0);     /* zero width */
        CHECK(surf_pool_alloc(&pool, 1, 801, 10) != 0);   /* wider than cap */
        CHECK(surf_pool_alloc(&pool, 1, 10, 571) != 0);   /* taller than cap */
        /* fill_ok: live-surface bounds, client-area bounds, wrap. */
        CHECK(surf_pool_fill_ok(&pool, 0, 400, 300, 0, 0, 400, 300));
        CHECK(surf_pool_fill_ok(&pool, 0, 300, 200, 10, 10, 100, 50));
        CHECK(!surf_pool_fill_ok(&pool, 4, 300, 200, 0, 0, 1, 1)); /* client > surface */
        CHECK(!surf_pool_fill_ok(&pool, 0, 401, 200, 0, 0, 1, 1));
        CHECK(!surf_pool_fill_ok(&pool, 0, 300, 301, 0, 0, 1, 1));
        CHECK(!surf_pool_fill_ok(&pool, 0, 300, 200, 0, 0, 0, 1));   /* zero width */
        CHECK(!surf_pool_fill_ok(&pool, 0, 300, 200, 300, 0, 1, 1)); /* x edge */
        CHECK(!surf_pool_fill_ok(&pool, 0, 300, 200, 0, 200, 1, 1)); /* y edge */
        CHECK(!surf_pool_fill_ok(&pool, 0, 300, 200, 250, 0, 51, 1));/* overhang */
        CHECK(!surf_pool_fill_ok(&pool, 0, 300, 200, 0xFFFFFF00u, 0, 0x200u, 1)); /* wrap */
        CHECK(!surf_pool_fill_ok(&pool, 1, 10, 10, 0, 0, 1, 1)); /* no live surface */
        /* px: absolute VA of a pixel inside the owning surface only. */
        CHECK(surf_pool_px(&pool, 0, 3, 2) ==
              (uint32_t)SURF_SEG0_VA + (2u * 400u + 3u) * 4u);
        CHECK(surf_pool_px(&pool, 4, 1, 1) ==
              (uint32_t)SURF_SEG0_VA + (400u * 300u + 240u + 1u) * 4u);
        CHECK(surf_pool_px(&pool, 1, 0, 0) == 0u); /* unallocated id */
        /* fit previews alloc without side effects. */
        CHECK(surf_pool_fit(&pool, 800, 570));
        CHECK(!surf_pool_fit(&pool, 801, 10));
        CHECK(!surf_pool_live(&pool, 1)); /* fit changed nothing */
        /* free: the freed run is reused by the next window that fits it. */
        surf_pool_free(&pool, 0);
        CHECK(!surf_pool_live(&pool, 0) && surf_pool_va(&pool, 0) == 0u);
        CHECK(surf_pool_alloc(&pool, 1, 400, 300) == 0);
        CHECK(surf_pool_va(&pool, 1) == (uint32_t)SURF_SEG0_VA);
        surf_pool_free(&pool, 1);
        /* coalesce: 400x300 + 240x200 are adjacent holes; only merged do
         * they hold a 500x300 window, and it lands at the segment base. */
        surf_pool_free(&pool, 4);
        CHECK(surf_pool_alloc(&pool, 2, 500, 300) == 0);
        CHECK(surf_pool_va(&pool, 2) == (uint32_t)SURF_SEG0_VA);
        surf_pool_free(&pool, 2);
        surf_pool_free(&pool, 2); /* double free is a no-op */
        CHECK(surf_pool_used_px(&pool) == 0u);
        /* Exhaustion: no segment holds a fourth max-size surface (segment
         * 1 is only 262144 px), and freeing one makes room again. */
        CHECK(surf_pool_alloc(&pool, 0, 800, 570) == 0);
        CHECK(surf_pool_alloc(&pool, 1, 800, 570) == 0);
        CHECK(surf_pool_alloc(&pool, 2, 800, 570) == 0);
        CHECK(surf_pool_alloc(&pool, 3, 800, 570) != 0);
        CHECK(!surf_pool_fit(&pool, 800, 570));
        surf_pool_free(&pool, 1);
        CHECK(surf_pool_fit(&pool, 800, 570)); /* coalesced run fits again */
        CHECK(surf_pool_alloc(&pool, 3, 800, 570) == 0);
        CHECK(surf_pool_used_px(&pool) == 3u * 800u * 570u);
    }

    /* ---- Windows 98 chrome metrics ---- */

    /* Chrome-win registry pick: topmost open entry wins within each mode;
     * the over/under split keeps the message-box-before-taskbar and
     * run-after-taskbar dispatch apart. */
    cw_open_flags[0] = cw_open_flags[1] = cw_open_flags[2] = 0;
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_ANY) == -1);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_OVER) == -1);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_UNDER) == -1);
    CHECK(chrome_win_pick(NULL, 3, CHROME_WIN_ANY) == -1);
    CHECK(chrome_win_pick(cw_fake, 0, CHROME_WIN_ANY) == -1);
    cw_open_flags[0] = 1; /* bottom entry only */
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_ANY) == 0);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_UNDER) == 0);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_OVER) == -1);
    cw_open_flags[1] = 1; /* + the over-taskbar entry */
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_ANY) == 1);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_OVER) == 1);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_UNDER) == 0);
    cw_open_flags[2] = 1; /* + the topmost under entry */
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_ANY) == 2);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_UNDER) == 2);
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_OVER) == 1);
    cw_open_flags[2] = 0;
    cw_open_flags[1] = 0; /* fall back down the stack */
    CHECK(chrome_win_pick(cw_fake, 3, CHROME_WIN_ANY) == 0);
    cw_open_flags[0] = 0;

    /* Readback parser: markers + hex decode over a synthetic grid. */
    {
        static char grid[8][80];
        static uint8_t out[64];
        uint32_t len = 99u, r;
        for (r = 0; r < 8u; r++)
            memset(grid[r], ' ', 80);
        memcpy(grid[1], "<<MOONREAD>>", 12);
        memcpy(grid[2], "48656c6c6f", 10); /* "Hello" */
        memcpy(grid[3], "<</MOONREAD 0>>", 15);
        CHECK(rb_scan(&grid[0][0], 8, 80, out, (uint32_t)sizeof(out), &len) == 1);
        CHECK(len == 5u && memcmp(out, "Hello", 5) == 0);
        /* error marker */
        memcpy(grid[3], "<</MOONREAD 1>>", 15);
        CHECK(rb_scan(&grid[0][0], 8, 80, out, (uint32_t)sizeof(out), &len) == 0);
        /* no end marker yet: incomplete */
        memset(grid[3], ' ', 80);
        CHECK(rb_scan(&grid[0][0], 8, 80, out, (uint32_t)sizeof(out), &len) == -1);
        /* uppercase hex + spaces between nibbles decode the same */
        memcpy(grid[2], "48 65 6C 6C 6F", 14);
        memcpy(grid[3], "xx <</MOONREAD 0>> yy", 21);
        CHECK(rb_scan(&grid[0][0], 8, 80, out, (uint32_t)sizeof(out), &len) == 1);
        CHECK(len == 5u && memcmp(out, "Hello", 5) == 0);
        /* odd nibble: incomplete, never partial garbage */
        memcpy(grid[2], "486", 3);
        CHECK(rb_scan(&grid[0][0], 8, 80, out, (uint32_t)sizeof(out), &len) == -1);
        /* no begin marker at all */
        memset(grid[1], ' ', 80);
        CHECK(rb_scan(&grid[0][0], 8, 80, out, (uint32_t)sizeof(out), &len) == -1);
        CHECK(rb_hexval('0') == 0 && rb_hexval('9') == 9 && rb_hexval('a') == 10 &&
              rb_hexval('F') == 15 && rb_hexval('g') == -1 && rb_hexval(' ') == -1);
    }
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
    /* Focused caption ramp: navy at the left edge, #1084D0 at the right,
     * linear between; an unfocused caption never calls it. */
    CHECK(WIN98_TITLE_END == 0x1084D0u);
    CHECK(chrome_title_rgb(0, 640) == WIN98_TITLE);
    CHECK(chrome_title_rgb(639, 640) == WIN98_TITLE_END);
    CHECK(chrome_title_rgb(640, 640) == WIN98_TITLE_END); /* clamp past the band */
    CHECK(chrome_title_rgb(0, 1) == WIN98_TITLE);         /* degenerate width */
    CHECK(chrome_title_rgb(320, 641) == 0x0842A8u);       /* exact midpoint */
    /* Frame split: border on the sides/bottom, title on top. */
    CHECK(chrome_client_x(40) == 43);
    CHECK(chrome_client_y(60) == 84);
    CHECK(chrome_client_w(300) == 294);
    CHECK(chrome_client_h(200) == 173);
    /* Control buttons: close is rightmost, then maximize, then minimize.
     * Paint and hit-test go through these two functions, so they must agree. */
    CHECK(chrome_btn_x(100, 300, 0) == 379);
    CHECK(chrome_btn_x(100, 300, 1) == 359);
    CHECK(chrome_btn_x(100, 300, 2) == 339);
    CHECK(CHROME_BTN_COUNT == 3 && CHROME_BTN_CLOSE == 0 && CHROME_BTN_MAX == 1 &&
          CHROME_BTN_MIN == 2);
    CHECK(chrome_btn_y(60) == 63);
    CHECK(chrome_btn_hit(100, 60, 300, 390, 69) == 0);  /* close */
    CHECK(chrome_btn_hit(100, 60, 300, 375, 69) == 1);  /* maximize */
    CHECK(chrome_btn_hit(100, 60, 300, 350, 69) == 2);  /* minimize */
    CHECK(chrome_btn_hit(100, 60, 300, 378, 69) == -1); /* gap after close */
    CHECK(chrome_btn_hit(100, 60, 300, 330, 69) == -1); /* title text */
    CHECK(chrome_btn_hit(100, 60, 300, 390, 62) == -1); /* above the buttons */
    CHECK(chrome_btn_hit(100, 60, 300, 390, 82) == -1); /* below the buttons */
    CHECK(chrome_title_chars(300) == 28);
    CHECK(chrome_title_chars(40) == 0);    /* too narrow for a title */
    /* Taskbar regions. */
    CHECK(!chrome_in_taskbar(569) && chrome_in_taskbar(570) && chrome_in_taskbar(599));
    CHECK(chrome_in_start(2, 580) && chrome_in_start(71, 580) && !chrome_in_start(72, 580) &&
          !chrome_in_start(2, 569));
    CHECK(chrome_taskbtn_x(0, 4) == 76 && chrome_taskbtn_x(1, 4) == 188);
    CHECK(chrome_taskbtn_hit(80, 580, 4) == 0);
    CHECK(chrome_taskbtn_hit(187, 580, 4) == -1); /* gap between buttons */
    CHECK(chrome_taskbtn_hit(200, 580, 4) == 1);
    /* Four windows keep the classic 110 px button; more windows share the
     * same strip, and every one of the nine surfaces still fits before the
     * notification area (the as-built numbers ARCHITECTURE.md quotes). */
    CHECK(chrome_taskbtn_w(4) == 110 && chrome_taskbtn_w(5) == 110);
    CHECK(chrome_taskbtn_w(8) == 73);
    CHECK(chrome_taskbtn_w(9) == 64);
    CHECK(chrome_taskbtn_w(0) == 110); /* defensive: nothing open */
    {
        uint32_t n, i;
        for (n = 1; n <= (uint32_t)WM_N; n++) /* bound: WM_N */
        {
            uint32_t w = chrome_taskbtn_w(n);
            CHECK(w >= 40 && w <= 110);
            for (i = 0; i < n; i++) /* bound: WM_N */
                CHECK(chrome_taskbtn_x(i, n) + w <= chrome_tray_x());
            CHECK(chrome_taskbtn_hit(chrome_taskbtn_x(n - 1, n) + w - 1, 580, n) == (int)n - 1);
        }
    }
    CHECK(chrome_flag_x(2) == 9 && chrome_start_text_x(2) == 26);
    CHECK(chrome_taskbtn_hit(75, 569, 4) == -1);  /* above the taskbar */
    /* Notification area: the tray's right edge is the screen edge, and the
     * status widgets + clock fit inside it without reaching the task buttons. */
    CHECK(chrome_tray_x() == 800 - CHROME_TRAY_W);
    CHECK(chrome_tray_icon_x(1) + 16u < chrome_tray_x() + CHROME_TRAY_SEP_X);
    CHECK(chrome_tray_clock_right() - 56u > chrome_tray_x() + CHROME_TRAY_SEP_X);
    CHECK(chrome_tray_clock_right() <= chrome_tray_x() + CHROME_TRAY_W);
    /* The panel is flush with the taskbar (XP's menu touches the bar), so
     * its bottom row is the bar's first row: CHROME_WORK_H - PANEL_H. */
    CHECK(chrome_panel_y() == CHROME_WORK_H - CHROME_PANEL_H);
    CHECK(chrome_panel_y() + CHROME_PANEL_H == CHROME_WORK_H);
    CHECK(chrome_in_panel(10, chrome_panel_y() + 4u));
    CHECK(!chrome_in_panel(10, chrome_panel_y() - 1u));
    /* Start menu rows: twelve bands inside the panel (eight windows, Run,
     * then the two machine-lifecycle controls), clear of header and footer, and
     * hit-testable by the same geometry the painter uses. Derived from the
     * row function rather than hardcoded pixels, so growing the menu again
     * does not need a new column of magic numbers. */
    CHECK(CHROME_MENU_N == 12);
    for (int i = 0; i < CHROME_MENU_N; i++)
    {
        uint32_t y = chrome_menu_row_y((uint32_t)i);
        CHECK(chrome_menu_hit(10, y) == i);           /* first row of the band */
        CHECK(chrome_menu_hit(10, y + 33u) == i);     /* last row of the band */
        CHECK(y >= chrome_panel_y() + CHROME_PANEL_HEAD);
        CHECK(y + CHROME_MENU_ROW_H <= chrome_menu_foot_y() - 4u);
    }
    CHECK(chrome_menu_hit(10, chrome_menu_row_y(0) - 1u) == -1);  /* header strip */
    CHECK(chrome_menu_hit(10, chrome_menu_foot_y()) == -1);       /* footer strip */
    CHECK(chrome_menu_hit(1, chrome_menu_row_y(3)) == -1);        /* outside the panel */
    CHECK(chrome_menu_hit(300, chrome_menu_row_y(3)) == -1);
    CHECK(chrome_menu_row_y(CHROME_MENU_N - 1) + CHROME_MENU_ROW_H + 4 <= chrome_menu_foot_y());
    CHECK(chrome_menu_row_y(0) >= chrome_panel_y() + CHROME_PANEL_HEAD);
    CHECK(2 + CHROME_MENU_TEXT_X + 19 * 8 <= 2 + CHROME_PANEL_W);
    /* Row -> action: the painter's labels and the click handler's effects
     * come from one table, so "Restart" can never power the machine off. */
    CHECK(chrome_menu_action(0) == CHROME_MENU_ACT_COMPUTER);
    CHECK(chrome_menu_action(1) == CHROME_MENU_ACT_BROWSER);
    CHECK(chrome_menu_action(2) == CHROME_MENU_ACT_EDITOR);
    CHECK(chrome_menu_action(3) == CHROME_MENU_ACT_CALC);
    CHECK(chrome_menu_action(4) == CHROME_MENU_ACT_MINES);
    CHECK(chrome_menu_action(5) == CHROME_MENU_ACT_PAINT);
    CHECK(chrome_menu_action(6) == CHROME_MENU_ACT_SOL);
    CHECK(chrome_menu_action(7) == CHROME_MENU_ACT_CHARMAP);
    CHECK(chrome_menu_action(8) == CHROME_MENU_ACT_TRASH);
    CHECK(chrome_menu_action(9) == CHROME_MENU_ACT_RUN);
    CHECK(chrome_menu_action(10) == CHROME_MENU_ACT_RESTART);
    CHECK(chrome_menu_action(11) == CHROME_MENU_ACT_OFF);
    CHECK(chrome_menu_action(12) == 0);
    /* The separator sits just above the first lifecycle row. */
    CHECK(CHROME_MENU_LIFE == 10);
    CHECK(chrome_menu_action(CHROME_MENU_LIFE) == CHROME_MENU_ACT_RESTART);
    /* The nine app rows carry an icon box; Run and the lifecycle rows do
     * not. */
    CHECK(chrome_menu_is_app(0) && chrome_menu_is_app(1) && chrome_menu_is_app(2) &&
          chrome_menu_is_app(3) && chrome_menu_is_app(4) && chrome_menu_is_app(5) &&
          chrome_menu_is_app(6) && chrome_menu_is_app(7) && chrome_menu_is_app(8));
    CHECK(!chrome_menu_is_app(9) && !chrome_menu_is_app(10) && !chrome_menu_is_app(11));
    /* Run dialog: centred on the work area, a field that fits its whole
     * text bound, and two buttons that hit-test where they are painted. */
    CHECK(chrome_run_x() == 230 && chrome_run_y() == 221);
    CHECK(chrome_run_field_x() + chrome_run_field_w() < chrome_run_x() + CHROME_RUN_W);
    CHECK((uint32_t)CHROME_RUN_TEXT_MAX * 8u + 6u <= chrome_run_field_w());
    CHECK(chrome_run_btn_y() + CHROME_RUN_BTN_H < chrome_run_y() + CHROME_RUN_H);
    CHECK(chrome_run_btn_x(0) + CHROME_RUN_BTN_W < chrome_run_btn_x(1));
    CHECK(chrome_run_btn_x(1) + CHROME_RUN_BTN_W < chrome_run_x() + CHROME_RUN_W);
    /* These numbers are measured, not invented: Win98 SE's comdlg32.dll
     * templates carry 50x14 dialog-unit buttons, which is 75x23 px at 96 dpi
     * for the 8 pt MS Shell Dlg template font, inset 6 DU (9 px) from the
     * frame and 4 DU (6 px) apart. Pinning them stops a tidy-looking
     * refactor from silently drifting off the reference geometry. */
    CHECK(CHROME_RUN_BTN_W == 75 && CHROME_RUN_BTN_H == 23);
    CHECK(CHROME_RUN_MARGIN == 9 && CHROME_RUN_GAP == 6);
    CHECK(chrome_run_field_x() == chrome_run_x() + 9u);
    CHECK(chrome_run_btn_x(1) + CHROME_RUN_BTN_W == chrome_run_x() + CHROME_RUN_W - 9u);
    CHECK(chrome_run_btn_x(1) - (chrome_run_btn_x(0) + CHROME_RUN_BTN_W) == 6u);
    CHECK(chrome_run_btn_y() + CHROME_RUN_BTN_H == chrome_run_y() + CHROME_RUN_H - 9u);
    CHECK(chrome_run_btn_hit(chrome_run_btn_x(0) + 4, chrome_run_btn_y() + 4) == CHROME_RUN_BTN_OK);
    CHECK(chrome_run_btn_hit(chrome_run_btn_x(1) + 4, chrome_run_btn_y() + 4) == CHROME_RUN_BTN_CANCEL);
    CHECK(chrome_run_btn_hit(chrome_run_x() + 10, chrome_run_y() + 10) == -1);
    CHECK(chrome_run_btn_hit(10, 10) == -1);
    CHECK(chrome_run_in_dialog(chrome_run_x(), chrome_run_y()));
    CHECK(!chrome_run_in_dialog(chrome_run_x() - 1, chrome_run_y()));
    CHECK(!chrome_run_in_dialog(chrome_run_x(), chrome_run_y() + CHROME_RUN_H));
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
    CHECK(wm_id_ok(0) && wm_id_ok(3) && wm_id_ok(4) && wm_id_ok(5) &&
          wm_id_ok(6) && wm_id_ok(WM_N - 1) && !wm_id_ok(WM_N));
    CHECK(wm_place_ok(40, 60, 300, 200));
    CHECK(wm_place_ok(40, 0, 300, 200));    /* desktop starts at the top row */
    CHECK(wm_place_ok(40, 370, 300, 200));  /* bottom edge meets the taskbar */
    CHECK(!wm_place_ok(40, 371, 300, 200)); /* ... but never covers it */
    CHECK(!wm_place_ok(40, 20, WM_MIN_W - 1, 200));
    CHECK(!wm_place_ok(40, 20, WM_MAX_W + 1, 200));
    CHECK(!wm_place_ok(40, 20, 300, WM_MIN_H - 1));
    CHECK(!wm_place_ok(40, 20, 300, WM_MAX_H + 1));
    CHECK(!wm_place_ok(790, 20, 40, 200));  /* off-frame */
    /* S4h: placement caps are the work area for every window; whether the
     * arena can hold the client is the surf pool's call at create time
     * (surf_pool_fit above), not placement's. The console keeps its own
     * branch because its client is not surface-backed: it may fill the
     * work area but never the frame edge or the taskbar. */
    CHECK(WM_CONSOLE_ID == WM_N - 1);
    CHECK(WM_MAX_W == 800 && WM_MAX_H == 570);
    CHECK(wm_place_ok(13, 16, 646, 427));
    CHECK(wm_place_ok_for(WM_CONSOLE_ID, 13, 16, 646, 427));
    CHECK(wm_place_ok_for(WM_CONSOLE_ID, 0, 0, 646, 427));
    CHECK(!wm_place_ok_for(WM_CONSOLE_ID, 13, 149, 646, 427));
    CHECK(!wm_place_ok_for(WM_CONSOLE_ID, 700, 16, 646, 427));
    CHECK(wm_place_ok_for(2, 40, 20, 300, 200));
    CHECK(wm_place_ok_for(2, 40, 20, 646, 200));
    CHECK(wm_client_x(40) == 43);
    CHECK(wm_client_y(60) == 84);
    CHECK(wm_client_w(300) == 294);
    CHECK(wm_client_h(200) == 173);
    CHECK(wm_z_clamp(9) == WM_N - 1);
    /* Title-bar drag: pointer keeps its grab offset, rect pins at edges. */
    CHECK(wm_drag_x(500, 40, 300) == 460);
    CHECK(wm_drag_x(10, 40, 300) == 0);    /* past the left edge */
    CHECK(wm_drag_x(790, 40, 300) == 500); /* right edge: 800 - w */
    CHECK(wm_drag_y(200, 10, 100) == 190);
    CHECK(wm_drag_y(5, 10, 100) == 0);
    CHECK(wm_drag_y(590, 10, 100) == 470); /* taskbar edge: 570 - h */
    /* Resize borders: 3px side/bottom bands, corners combine, the caption
     * band is not a top edge (a caption press must keep dragging). */
    CHECK(wm_resize_edge(100, 50, 300, 200, 100, 51) == WM_EDGE_LEFT);
    CHECK(wm_resize_edge(100, 50, 300, 200, 102, 200) == WM_EDGE_LEFT);
    CHECK(wm_resize_edge(100, 50, 300, 200, 103, 200) == 0);
    CHECK(wm_resize_edge(100, 50, 300, 200, 399, 100) == WM_EDGE_RIGHT);
    CHECK(wm_resize_edge(100, 50, 300, 200, 397, 100) == WM_EDGE_RIGHT);
    CHECK(wm_resize_edge(100, 50, 300, 200, 396, 100) == 0);
    CHECK(wm_resize_edge(100, 50, 300, 200, 200, 249) == WM_EDGE_BOTTOM);
    CHECK(wm_resize_edge(100, 50, 300, 200, 200, 247) == WM_EDGE_BOTTOM);
    CHECK(wm_resize_edge(100, 50, 300, 200, 200, 246) == 0);
    CHECK(wm_resize_edge(100, 50, 300, 200, 399, 249) == (WM_EDGE_RIGHT | WM_EDGE_BOTTOM));
    CHECK(wm_resize_edge(100, 50, 300, 200, 101, 249) == (WM_EDGE_LEFT | WM_EDGE_BOTTOM));
    CHECK(wm_resize_edge(100, 50, 300, 200, 99, 100) == 0);
    CHECK(wm_resize_edge(100, 50, 300, 200, 400, 100) == 0);
    CHECK(wm_resize_edge(100, 50, 300, 200, 200, 250) == 0);
    /* Border drag: the opposite edge stays put, the dragged edge follows
     * the pointer, and the frame/work-area caps win at the extremes. */
    {
        uint32_t x = 100, y = 50, w = 300, h = 200;
        wm_resize_drag(WM_EDGE_RIGHT, 499, 100, &x, &y, &w, &h);
        CHECK(x == 100 && y == 50 && w == 400 && h == 200);
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_RIGHT, 50, 100, &x, &y, &w, &h);
        CHECK(x == 100 && w == WM_MIN_W); /* never crosses the left edge */
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_RIGHT, 790, 100, &x, &y, &w, &h);
        CHECK(x == 100 && w == 691); /* right edge is px + 1 */
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_RIGHT, 900, 100, &x, &y, &w, &h);
        CHECK(x == 100 && w == 700); /* frame edge: 800 - x */
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_LEFT, 150, 100, &x, &y, &w, &h);
        CHECK(x == 150 && w == 250);
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_LEFT, 399, 100, &x, &y, &w, &h);
        CHECK(x == 400 - WM_MIN_W && w == WM_MIN_W);
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_LEFT, -20, 100, &x, &y, &w, &h);
        CHECK(x == 0 && w == 400); /* frame edge: right stays at 400 */
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_BOTTOM, 100, 349, &x, &y, &w, &h);
        CHECK(y == 50 && h == 300);
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_BOTTOM, 100, 10, &x, &y, &w, &h);
        CHECK(y == 50 && h == WM_MIN_H);
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_BOTTOM, 100, 590, &x, &y, &w, &h);
        CHECK(y == 50 && h == 520); /* taskbar edge: 570 - y */
        x = 100; y = 50; w = 300; h = 200;
        wm_resize_drag(WM_EDGE_LEFT | WM_EDGE_BOTTOM, 150, 349, &x, &y, &w, &h);
        CHECK(x == 150 && y == 50 && w == 250 && h == 300);
    }
    /* wm_fit_rect moves a rect back inside the frame without resizing it. */
    {
        uint32_t x = 700, y = 500;
        CHECK(wm_fit_rect(&x, &y, 300, 200));
        CHECK(x == 500 && y == 370);
        x = 0; y = 0;
        CHECK(!wm_fit_rect(&x, &y, 801, 200));
        CHECK(!wm_fit_rect(&x, &y, 300, 571));
        CHECK(!wm_fit_rect(&x, &y, 0, 100));
        x = 0; y = 50;
        CHECK(wm_fit_rect(&x, &y, 800, 570));
        CHECK(x == 0 && y == 0);
    }
    /* A menu band is extra NON-CLIENT height: the outer rect grows by
     * CHROME_MENUBAR_H and the client keeps its size and position relative
     * to the caption. The surface cap still applies to the client. */
    CHECK(CHROME_MENUBAR_H == 20);
    CHECK(wm_client_y_menu(60, 0) == 84);
    CHECK(wm_client_y_menu(60, 1) == 104);
    CHECK(wm_client_h_menu(200, 0) == 173);
    CHECK(wm_client_h_menu(200, 1) == 153);
    CHECK(wm_client_h_menu(47, 1) == 0); /* caption alone: no client row */
    CHECK(WM_MAX_H == 570);              /* the whole work area */
    CHECK(wm_client_h_menu(WM_MAX_H, 1) == 523); /* caption + band out */
    CHECK(wm_client_h_menu(WM_MAX_H, 0) == 543);
    CHECK(wm_place_ok(0, 0, 100, WM_MAX_H));
    CHECK(!wm_place_ok(0, 0, 100, WM_MAX_H + 1u));
    /* Common message box: centred in the work area, right-aligned buttons. */
    CHECK(chrome_mbox_x() == 220 && chrome_mbox_y() == 210);
    CHECK(chrome_mbox_text_x() == 232 && chrome_mbox_text_y() == 248);
    CHECK(chrome_mbox_btn_y() == 325);
    CHECK(chrome_mbox_btn_x(2, 0) == 412 && chrome_mbox_btn_x(2, 1) == 493);
    CHECK(chrome_mbox_btn_x(1, 0) == 493);
    CHECK(chrome_mbox_btn_hit(420, 330, 2) == 0);
    CHECK(chrome_mbox_btn_hit(500, 330, 2) == 1);
    CHECK(chrome_mbox_btn_hit(420, 330, 1) == -1); /* OK-only: button moved right */
    CHECK(chrome_mbox_btn_hit(500, 330, 1) == 0);
    CHECK(chrome_mbox_in_dialog(220, 210) && !chrome_mbox_in_dialog(219, 210));
    /* Common file dialog: centred, six list rows, field right of the Up
     * button, Accept/Cancel like the message box. */
    CHECK(chrome_fdlg_x() == 220 && chrome_fdlg_y() == 169);
    CHECK(chrome_fdlg_x() + CHROME_FDLG_W <= GUI_W &&
          chrome_fdlg_y() + CHROME_FDLG_H == 401);
    CHECK(chrome_fdlg_list_x() == 232 && chrome_fdlg_list_y() == 201);
    CHECK(chrome_fdlg_list_w() == 336 && chrome_fdlg_list_h() == 120);
    CHECK(chrome_fdlg_row_at(201, 6) == 0);
    CHECK(chrome_fdlg_row_at(201 + 20u * 5u + 19u, 6) == 5);
    CHECK(chrome_fdlg_row_at(201 + 120u, 6) == -1); /* below the list */
    CHECK(chrome_fdlg_row_at(200, 6) == -1);        /* above the list */
    CHECK(chrome_fdlg_row_at(201 + 40u, 2) == -1);  /* past live children */
    CHECK(chrome_fdlg_field_y() == 333 && chrome_fdlg_field_x() == 320);
    CHECK(chrome_fdlg_field_w() == 248);
    CHECK(chrome_fdlg_up_hit(232, 333) && chrome_fdlg_up_hit(271, 355));
    CHECK(!chrome_fdlg_up_hit(272, 333) && !chrome_fdlg_up_hit(232, 356));
    CHECK(chrome_fdlg_btn_y() == 366);
    CHECK(chrome_fdlg_btn_x(0) == 412 && chrome_fdlg_btn_x(1) == 493);
    CHECK(chrome_fdlg_btn_x(1) + CHROME_RUN_BTN_W ==
          chrome_fdlg_x() + CHROME_FDLG_W - CHROME_FDLG_MARGIN);
    CHECK(chrome_fdlg_btn_hit(420, 370) == CHROME_FDLG_BTN_ACCEPT);
    CHECK(chrome_fdlg_btn_hit(500, 370) == CHROME_FDLG_BTN_CANCEL);
    CHECK(chrome_fdlg_btn_hit(490, 370) == -1); /* the gap */
    CHECK(chrome_fdlg_btn_hit(420, 365) == -1); /* above the buttons */
    CHECK(chrome_fdlg_in_dialog(220, 169) && !chrome_fdlg_in_dialog(219, 169));
    CHECK(!chrome_fdlg_in_dialog(220, 169 + CHROME_FDLG_H));
    /* display RPC tags and 12-bit colour expansion. */
    CHECK(GUI_RPC_FILL == 6u);
    CHECK(GUI_RPC_WM_CREATE == 7u && GUI_RPC_WM_DESTROY == 8u);
    CHECK(GUI_RPC_COMPOSE == 9u && GUI_RPC_WM_FILL == 10u);
    CHECK(GUI_RPC_WM_TEXT == 11u && GUI_RPC_WM_RAISE == 12u);
    CHECK(GUI_RPC_WM_TITLE == 13u && GUI_RPC_WM_COLOR == 14u);
    CHECK(GUI_RPC_WM_RECT == 15u && GUI_RPC_WM_PAINT == 16u);
    CHECK(GUI_RPC_WM_TEXT_RGB == 17u);
    /* DRAIN is the batch flush (reply, no present); COMPOSE is the frame. */
    CHECK(GUI_RPC_DRAIN == 22u);
    CHECK(GUI_RPC_WM_MENU == 23u && GUI_RPC_WM_MSG == 24u);
    CHECK(GUI_WM_MENUBAR == 0x1u);
    CHECK(GUI_MSG_MORE == 0x80000000u && GUI_MSG_QUESTION == 0x40000000u);
    CHECK(GUI_EV_COMMAND == 0xE007u && GUI_EV_MBOX == 0xE008u);
    CHECK(GUI_EV_SIZE == 0xE009u && GUI_EV_PAINT == 0xE00Au);
    CHECK(GUI_EV_KEYDOWN == GUI_EV_KEY && GUI_EV_KEY == 0xE004u);
    CHECK(GUI_RPC_CLIP_SET == 25u && GUI_RPC_CLIP_GET == 26u &&
          GUI_EV_CLIPBOARD == 0xE00Bu);
    CHECK(GUI_CLIP_MAX == 512u && GUI_CLIP_MORE == 0x80000000u);
    CHECK(GUI_RPC_FILEDLG == 27u && GUI_RPC_FILEDLG_GET == 28u &&
          GUI_EV_FILEDLG == 0xE00Cu);
    CHECK(GUI_FDLG_OPEN == 1u && GUI_FDLG_SAVE == 2u &&
          GUI_FDLG_OK == 1u && GUI_FDLG_CANCEL == 2u);
    CHECK(GUI_RPC_FILE_READ == 29u && GUI_RPC_FILE_READ_GET == 30u &&
          GUI_EV_FILEREAD == 0xE00Du);
    CHECK(GUI_READ_OK == 1u && GUI_READ_ERR == 2u && GUI_FRD_MAX == 1024u);
    CHECK(GUI_MBOX_OK == 1u && GUI_MBOX_CANCEL == 2u);
    /* Silent paint rides a tag bit, so masking it must give the tag back and
     * leave the id in word 0 untouched: an app batches calls by ASEND with
     * this flag and the server still routes them by (tag, id). */
    CHECK(GUI_RPC_SILENT == 0x80000000u);
    CHECK((GUI_RPC_TAG(GUI_RPC_W0(GUI_RPC_WM_PAINT | GUI_RPC_SILENT, 5u)) &
           ~GUI_RPC_SILENT) == GUI_RPC_WM_PAINT);
    CHECK(GUI_RPC_ID(GUI_RPC_W0(GUI_RPC_WM_PAINT | GUI_RPC_SILENT, 5u)) == 5u);
    /* The id lives in word 0's high half, so it no longer steals bits from
     * a coordinate: every window id round-trips. */
    CHECK(GUI_RPC_TAG(GUI_RPC_W0(GUI_RPC_WM_TEXT, 8u)) == GUI_RPC_WM_TEXT);
    CHECK(GUI_RPC_ID(GUI_RPC_W0(GUI_RPC_WM_TEXT, 8u)) == 8u);
    CHECK(GUI_RPC_ID(GUI_RPC_W0(GUI_RPC_WM_FILL, GUI_WM_ANY_ID)) == GUI_WM_ANY_ID);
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
        const char *s = "File System";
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
    /* The UI face is shared with the apps (gui/font_ui.h): the server and a
     * client must advance by the same widths or a run lands off its cell. */
    {
        const char *s = "Calculator";
        uint32_t w = 0, n;
        for (n = 0; s[n] != '\0'; n++)
        {
            uint32_t a = text_adv(s[n], gui_font8x16[(unsigned char)s[n]]);
            CHECK(a >= 1u && a <= TEXT_GLYPH_W);
            w += a;
        }
        CHECK(w < n * TEXT_GLYPH_W);
        CHECK(text_adv('i', gui_font8x16['i']) < text_adv('M', gui_font8x16['M']));
        CHECK(text_adv(' ', gui_font8x16[' ']) == TEXT_SPACE_W);
        CHECK(gui_font8x16['A'][0] == 0u && gui_font8x16['A'][3] != 0u);
    }
    CHECK(cursor_clamp_x(-3) == 0);
    CHECK(cursor_clamp_x(900) == 799);
    CHECK(cursor_clamp_y(-3) == 0);
    CHECK(cursor_clamp_y(900) == 599);
    /* ---- Notepad document model (editor.h) ------------------------------ *
     * Every editing rule the window relies on: insert at the caret, split and
     * join lines, the page bounds (a full page refuses instead of eating
     * text), caret motion that clamps on a shorter line, and the save path's
     * byte view of the page. */
    {
        static ed_t e;
        uint32_t i, pos;

        CHECK(ED_LINES == ED_ROWS && ED_LINE_MAX == ED_COLS);
        CHECK(ED_CLIENT_W <= SURF_MAX_W && ED_CLIENT_H <= SURF_MAX_H);
        CHECK(ED_CLIENT_H <= WM_MAX_H - CHROME_H - CHROME_BORDER);
        ed_init(&e);
        CHECK(e.used == 1 && e.row == 0 && e.col == 0 && e.dirty == 0);
        CHECK(ed_empty(&e) && ed_chars(&e) == 0 && ed_bytes(&e) == 0);

        /* Typing appends and pushes the caret. */
        CHECK(ed_insert(&e, 'a') && ed_insert(&e, 'b') && ed_insert(&e, 'c'));
        CHECK(ed_len(&e, 0) == 3 && e.col == 3 && e.dirty == 1);
        /* Insert in the middle shifts the tail, not the head. */
        ed_place(&e, 0, 1);
        CHECK(ed_insert(&e, 'X'));
        CHECK(e.line[0][0] == 'a' && e.line[0][1] == 'X' && e.line[0][2] == 'b' &&
              e.line[0][3] == 'c' && e.line[0][4] == '\0');
        CHECK(e.col == 2 && ed_len(&e, 0) == 4);
        /* Non-printable input is refused, not stored. */
        CHECK(!ed_insert(&e, '\n') && !ed_insert(&e, 0x7F));

        /* Enter splits at the caret; the tail moves to the new line. */
        CHECK(ed_newline(&e));
        CHECK(e.used == 2 && e.row == 1 && e.col == 0);
        CHECK(ed_len(&e, 0) == 2 && ed_len(&e, 1) == 2);
        CHECK(e.line[0][0] == 'a' && e.line[0][1] == 'X');
        CHECK(e.line[1][0] == 'b' && e.line[1][1] == 'c');
        /* The page view counts the newline between the lines. */
        CHECK(ed_bytes(&e) == 5);
        CHECK(ed_byte(&e, 0, &pos) == 'a' && pos == 0);
        CHECK(ed_byte(&e, 2, &pos) == '\n' && pos == 0);
        CHECK(ed_byte(&e, 3, &pos) == 'b' && pos == 0);
        CHECK(ed_byte(&e, 4, &pos) == 'c' && pos == 1);
        CHECK(ed_byte(&e, 5, NULL) == -1);

        /* Backspace at column 0 joins the line onto the previous one. */
        CHECK(ed_backspace(&e));
        CHECK(e.used == 1 && e.row == 0 && e.col == 2);
        CHECK(ed_len(&e, 0) == 4); /* "aXbc" */
        CHECK(e.line[0][2] == 'b' && e.line[0][3] == 'c');
        /* ... and a join that would overflow the column bound is refused, so
         * the text stays put instead of being truncated. */
        ed_init(&e);
        for (i = 0; i < (uint32_t)ED_LINE_MAX; i++) /* fill line 0 */
            CHECK(ed_insert(&e, 'q'));
        CHECK(!ed_insert(&e, 'z')); /* full line: refuses */
        CHECK(ed_len(&e, 0) == (uint32_t)ED_LINE_MAX);
        ed_end(&e);
        CHECK(ed_newline(&e) && ed_len(&e, 1) == 0);
        CHECK(ed_backspace(&e)); /* empty tail joins cleanly */
        CHECK(e.used == 1 && ed_len(&e, 0) == (uint32_t)ED_LINE_MAX);
        CHECK(ed_insert(&e, 'y') == 0); /* still full */

        /* Delete removes under the caret, then pulls the next line up. */
        ed_init(&e);
        CHECK(ed_insert(&e, 'a') && ed_insert(&e, 'b'));
        CHECK(ed_newline(&e));
        CHECK(ed_insert(&e, 'c'));
        ed_place(&e, 0, 0);
        CHECK(ed_delete(&e));
        CHECK(ed_len(&e, 0) == 1 && e.line[0][0] == 'b');
        ed_end(&e);
        CHECK(ed_delete(&e)); /* end of line: pulls line 1 up */
        CHECK(e.used == 1 && ed_len(&e, 0) == 2);
        CHECK(e.line[0][0] == 'b' && e.line[0][1] == 'c');
        ed_end(&e);
        CHECK(!ed_delete(&e)); /* nothing left to the right */

        /* Caret motion: cross line boundaries, clamp on short lines. */
        ed_init(&e);
        CHECK(ed_insert(&e, 'x') && ed_insert(&e, 'y'));
        CHECK(ed_newline(&e) && ed_insert(&e, 'z'));
        ed_home(&e);
        ed_up(&e);
        CHECK(e.row == 0 && e.col == 0);
        ed_left(&e); /* column 0 of row 0: nowhere left */
        CHECK(e.row == 0 && e.col == 0);
        ed_end(&e);
        CHECK(e.col == 2);
        ed_right(&e); /* end of line: wraps to the next line's head */
        CHECK(e.row == 1 && e.col == 0);
        ed_end(&e);
        ed_right(&e);
        CHECK(e.row == 1 && e.col == 1); /* last line: stays */
        ed_down(&e);
        CHECK(e.row == 1);
        ed_up(&e); /* keeps the column: row 0 is long enough for it */
        CHECK(e.row == 0 && e.col == 1);
        ed_place(&e, 1, 99); /* past the text: lands after it */
        CHECK(e.row == 1 && e.col == 1);
        ed_place(&e, 99, 0); /* below the document: lands on the last line */
        CHECK(e.row == 1 && e.col == 0);

        /* A full page refuses Enter instead of overwriting the last line. */
        ed_init(&e);
        for (i = 1; i < (uint32_t)ED_LINES; i++) /* 12 lines */
            CHECK(ed_newline(&e));
        CHECK(e.used == (uint32_t)ED_LINES);
        CHECK(!ed_newline(&e));
        CHECK(e.used == (uint32_t)ED_LINES && e.row == (uint32_t)ED_LINES - 1u);

        /* Hit tests: the Save button, and the cell under the page pointer. */
        CHECK(ed_save_hit(ED_SAVE_X, ED_SAVE_Y));
        CHECK(ed_save_hit(ED_SAVE_X + ED_SAVE_W - 1u, ED_SAVE_Y + ED_SAVE_H - 1u));
        CHECK(!ed_save_hit(ED_SAVE_X + ED_SAVE_W, ED_SAVE_Y));
        CHECK(ed_page_hit(ED_PAD_X, (uint32_t)ED_TOOLBAR_H + ED_PAD_Y, &i, &pos));
        CHECK(i == 0 && pos == 0);
        CHECK(ed_page_hit(ED_PAD_X + 5u * ED_CELL_W + 7u,
                          (uint32_t)ED_TOOLBAR_H + ED_PAD_Y + 3u * ED_CELL_H + 15u, &i, &pos));
        CHECK(i == 3 && pos == 5);
        CHECK(!ed_page_hit(ED_PAD_X, (uint32_t)ED_TOOLBAR_H, NULL, NULL)); /* toolbar band */
        CHECK(!ed_page_hit(0, (uint32_t)ED_TOOLBAR_H + ED_PAD_Y, NULL, NULL));
        CHECK(!ed_save_hit(ED_PAD_X, (uint32_t)ED_TOOLBAR_H + ED_PAD_Y));

        /* Resized client: the page is the whole white area between the
         * toolbar and the status strip, so a press below or right of the
         * default document grid still hits its (clamped-by-ed_place) cell,
         * and the default-size hit test is unchanged. */
        {
            uint32_t cw2 = (uint32_t)ED_CLIENT_W + 100u, ch2 = (uint32_t)ED_CLIENT_H + 60u;
            uint32_t y1 = ch2 - (uint32_t)ED_STATUS_H;
            CHECK(ed_page_hit_client(ED_PAD_X, (uint32_t)ED_TOOLBAR_H + ED_PAD_Y, cw2, ch2, &i, &pos));
            CHECK(i == 0 && pos == 0);
            CHECK(ed_page_hit_client(cw2 - 1u, y1 - 1u, cw2, ch2, &i, &pos));
            CHECK(i > (uint32_t)ED_ROWS && pos > (uint32_t)ED_COLS); /* clamped by ed_place */
            CHECK(!ed_page_hit_client(cw2 - 1u, y1, cw2, ch2, NULL, NULL)); /* status strip */
            CHECK(!ed_page_hit_client(ED_PAD_X, (uint32_t)ED_TOOLBAR_H, cw2, ch2, NULL, NULL));
            CHECK(!ed_page_hit_client(cw2, y1 - 1u, cw2, ch2, NULL, NULL)); /* outside */
            CHECK(ed_page_hit(ED_PAD_X + 5u * ED_CELL_W + 7u,
                              (uint32_t)ED_TOOLBAR_H + ED_PAD_Y + 3u * ED_CELL_H + 15u, &i, &pos));
            CHECK(i == 3 && pos == 5);
        }
    }
    printf("PASS: test_gui\n");
    return 0;
}
