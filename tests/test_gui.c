/* tests/test_gui.c - KATs for the GUI geometry headers:
 * rect.h, pci.h, surf.h, chrome.h, cursor.h, wm.h, display.h. */
#include <stdio.h>
#include <string.h>
#include "../userspace/gui/rect.h"
#include "../userspace/gui/pci.h"
#include "../userspace/gui/surf.h"
#include "../userspace/gui/chrome.h"
#include "../userspace/gui/cursor.h"
#include "../userspace/gui/wm.h"
#include "../userspace/gui/display.h"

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
    /* Chrome band is server-only. */
    CHECK(chrome_y_ok(0) && chrome_y_ok(19) && !chrome_y_ok(20));
    /* wm: outer rect bounds, client-area split, z clamp. */
    CHECK(wm_id_ok(0) && wm_id_ok(3) && !wm_id_ok(4));
    CHECK(wm_place_ok(40, 60, 300, 200));
    CHECK(!wm_place_ok(40, 0, 300, 200));   /* chrome band */
    CHECK(!wm_place_ok(40, 20, WM_MIN_W - 1, 200));
    CHECK(!wm_place_ok(40, 20, WM_MAX_W + 1, 200));
    CHECK(!wm_place_ok(40, 20, 300, WM_MIN_H - 1));
    CHECK(!wm_place_ok(40, 20, 300, WM_MAX_H + 1));
    CHECK(!wm_place_ok(790, 20, 40, 200));  /* off-frame */
    CHECK(wm_client_x(40) == 41);
    CHECK(wm_client_y(60) == 60 + CHROME_H);
    CHECK(wm_client_w(300) == 298);
    CHECK(wm_client_h(200) == 200 - CHROME_H - 1);
    CHECK(wm_z_clamp(9) == 3);
    /* display RPC tags and 12-bit colour expansion. */
    CHECK(GUI_RPC_FILL == 6u);
    CHECK(GUI_RPC_WM_CREATE == 7u && GUI_RPC_WM_DESTROY == 8u);
    CHECK(GUI_RPC_COMPOSE == 9u && GUI_RPC_WM_FILL == 10u);
    CHECK(GUI_RPC_WM_TEXT == 11u && GUI_RPC_WM_RAISE == 12u);
    CHECK(GUI_RGB12_EXPAND(GUI_RGB12(15, 0, 0)) == 0x00FF0000u);
    CHECK(GUI_RGB12_EXPAND(GUI_RGB12(0, 15, 15)) == 0x0000FFFFu);
    CHECK(cursor_clamp_x(-3) == 0);
    CHECK(cursor_clamp_x(900) == 799);
    printf("PASS: test_gui\n");
    return 0;
}
