/* tests/test_compositor.c — window layout, z-order and occlusion (host only).
 *
 * Build: gcc -Wall -Wextra -Werror -o /tmp/test_compositor \
 *          tests/test_compositor.c && /tmp/test_compositor
 */
#include <stdio.h>
#include <stdint.h>

#include "../userspace/gui/compositor.c"

static int failures;
#define CHECK(cond, why) do { \
    if (!(cond)) { printf("FAIL: %s (line %d)\n", why, __LINE__); failures++; } \
} while (0)

static void reset(void)
{
    for (uint32_t i = 0; i < WM_N; i++)
        (void)wm_destroy(i);
}

int main(void)
{
    wm_info_t wi;
    uint32_t order[WM_N];

    printf("=== test_compositor ===\n");

    CHECK(wm_compose() == 0, "empty");
    CHECK(wm_create(0, 0, 20, 40, 48) == 0, "create 0");
    CHECK(wm_compose() == 1, "one visible");
    CHECK(wm_active() == 0, "only window is active");

    /* Identical rect on top fully hides the older window. */
    CHECK(wm_create(1, 0, 20, 40, 48) == 0, "create 1");
    CHECK(wm_compose() == 1, "exact overlap hides lower");

    /* A small window above leaves the middle window partly visible. */
    CHECK(wm_create(2, 10, 20, 20, 48) == 0, "create 2");
    CHECK(wm_compose() == 2, "partial occlusion keeps both");

    /* Removing the full cover exposes the bottom window again. */
    CHECK(wm_destroy(1) == 0, "destroy 1");
    CHECK(wm_compose() == 2, "destroy exposes lower");

    /* A new full-frame window covers everything below it. */
    CHECK(wm_create(3, 0, 20, 40, 48) == 0, "create 3");
    CHECK(wm_compose() == 1, "top window covers all");

    /* Destroy and recreate: z-order is fresh, slot is reusable. */
    CHECK(wm_destroy(3) == 0, "destroy 3");
    CHECK(wm_compose() == 2, "uncovered again");
    CHECK(wm_create(3, 0, 20, 40, 48) == 0, "recreate 3");
    CHECK(wm_compose() == 1, "recreated on top");

    /* Union coverage: two adjacent windows together hide a lower one,
     * though neither hides it alone. */
    reset();
    CHECK(wm_create(0, 0, 20, 40, 48) == 0, "union base");
    CHECK(wm_create(1, 0, 20, 20, 48) == 0, "union left");
    CHECK(wm_create(2, 20, 20, 20, 48) == 0, "union right");
    CHECK(wm_compose() == 2, "union hides base");

    /* Validation fails closed. */
    CHECK(wm_create(0, 0, 20, 40, 48) == -1, "duplicate id");
    CHECK(wm_create(3, 0, 560, 40, 48) == -1, "taskbar band rejected");
    CHECK(wm_create(3, 0, 20, 0, 48) == -1, "zero width rejected");
    CHECK(wm_create(3, 790, 20, 40, 48) == -1, "off-frame rejected");
    CHECK(wm_create(WM_N, 0, 20, 40, 48) == -1, "id out of range");
    CHECK(wm_destroy(3) == -1, "destroy unused");
    CHECK(wm_destroy(WM_N + 2) == -1, "destroy bad id");

    /* wm_get copies the stored outer rect. */
    reset();
    CHECK(wm_create(2, 100, 50, 300, 200) == 0, "get create");
    CHECK(wm_get(2, &wi) == 0, "get ok");
    CHECK(wi.id == 2 && wi.x == 100 && wi.y == 50 && wi.w == 300 && wi.h == 200,
          "get values");
    CHECK(wi.menubar == 0, "new window has no menu band");
    CHECK(wm_set_menubar(2, 1) == 0, "set menubar");
    CHECK(wm_get(2, &wi) == 0 && wi.menubar == 1, "menubar copied");
    CHECK(wm_set_menubar(2, 0) == 0, "clear menubar");
    CHECK(wm_get(2, &wi) == 0 && wi.menubar == 0, "menubar cleared");
    CHECK(wm_set_menubar(0, 1) == -1, "menubar unused");
    CHECK(wm_get(0, &wi) == -1, "get unused");
    CHECK(wm_get(2, NULL) == -1, "get null");

    /* Hit-testing: topmost window under the pixel, then raise changes it. */
    reset();
    CHECK(wm_create(2, 20, 20, 100, 100) == 0, "hit create 2");
    CHECK(wm_create(3, 40, 40, 100, 100) == 0, "hit create 3");
    CHECK(wm_hit(30, 30) == 2, "hit only window 2");
    CHECK(wm_hit(60, 60) == 3, "overlap picks the top");
    CHECK(wm_hit(130, 130) == 3, "hit only window 3");
    CHECK(wm_hit(500, 400) == -1, "desktop miss");
    CHECK(wm_raise(2) == 0, "raise 2");
    CHECK(wm_hit(60, 60) == 2, "raised window is on top");
    CHECK(wm_raise(9) == -1, "raise bad id");
    CHECK(wm_raise(0) == -1, "raise unused");

    /* wm_order: bottom first, last entry is the top window. */
    CHECK(wm_order(order, WM_N) == 2, "order count");
    CHECK(order[0] == 3 && order[1] == 2, "order after raise");
    CHECK(wm_order(order, 1) == 1, "order cap");
    CHECK(wm_order(NULL, WM_N) == 0, "order null");

    /* Title-bar drag: wm_move keeps the size and z, re-checks placement. */
    reset();
    CHECK(wm_create(1, 100, 50, 300, 200) == 0, "move create");
    CHECK(wm_move(1, 200, 100) == 0, "move ok");
    CHECK(wm_get(1, &wi) == 0 && wi.x == 200 && wi.y == 100 && wi.w == 300 && wi.h == 200,
          "move applied");
    CHECK(wm_move(1, 501, 100) == -1, "move off the right edge");
    CHECK(wm_move(1, 100, 373) == -1, "move onto the taskbar");
    CHECK(wm_get(1, &wi) == 0 && wi.x == 200 && wi.y == 100, "rejected moves leave the rect");
    CHECK(wm_move(1, 0, 0) == 0, "move to the origin");
    CHECK(wm_hit(150, 10) == 1, "hit follows the move");
    CHECK(wm_move(9, 0, 0) == -1, "move bad id");
    CHECK(wm_move(0, 0, 0) == -1, "move unused");

    /* Resize: wm_resize records a new outer rect after the same placement
     * checks as create/move. The caller has already reallocated the client
     * surface, so the model only has to keep paint, hit-test and occlusion
     * agreeing on the new geometry. */
    reset();
    CHECK(wm_create(1, 100, 50, 300, 200) == 0, "resize create");
    CHECK(wm_resize(1, 100, 50, 400, 300) == 0, "resize ok");
    CHECK(wm_get(1, &wi) == 0 && wi.x == 100 && wi.y == 50 && wi.w == 400 && wi.h == 300,
          "resize applied");
    CHECK(wm_hit(490, 340) == 1, "hit follows the resize");
    CHECK(wm_resize(1, 100, 50, WM_MAX_W + 1u, 300) == -1, "resize wider than the cap");
    CHECK(wm_resize(1, 100, 50, 400, WM_MAX_H + 1u) == -1, "resize taller than the cap");
    CHECK(wm_resize(1, 700, 500, 300, 200) == -1, "resize off-frame");
    CHECK(wm_resize(1, 100, 50, WM_MIN_W - 1u, 300) == -1, "resize below the min width");
    CHECK(wm_get(1, &wi) == 0 && wi.w == 400 && wi.h == 300, "rejected resize leaves the rect");
    CHECK(wm_resize(9, 0, 0, 100, 100) == -1, "resize bad id");
    CHECK(wm_resize(0, 0, 0, 100, 100) == -1, "resize unused");

    /* Maximize: the target is the whole work area; committing saves the
     * current rect as the restore rect and flags the window. Toggling back
     * targets the saved rect and clears the flag. A plain setter clears
     * the flag without touching the saved rect. */
    {
        uint32_t tx, ty, tw, th;
        wm_info_t before;
        CHECK(wm_get(1, &wi) == 0 && wi.maximized == 0, "starts unmaximized");
        CHECK(wm_maximize_target(1, &tx, &ty, &tw, &th) == 0, "max target ok");
        CHECK(tx == 0 && ty == 0 && tw == GUI_W && th == CHROME_WORK_H,
              "max target is the work area");
        CHECK(wm_get(1, &before) == 0, "capture before");
        CHECK(wm_resize(1, tx, ty, tw, th) == 0, "apply max rect");
        CHECK(wm_commit_maximize(1, &before) == 0, "commit max");
        CHECK(wm_get(1, &wi) == 0 && wi.maximized == 1 && wi.w == GUI_W,
              "maximized flag set");
        CHECK(wm_maximize_target(1, &tx, &ty, &tw, &th) == 0, "restore target ok");
        CHECK(tx == before.x && ty == before.y && tw == before.w && th == before.h,
              "restore target is the saved rect");
        CHECK(wm_resize(1, tx, ty, tw, th) == 0, "apply restore rect");
        CHECK(wm_get(1, &before) == 0, "capture before restore");
        CHECK(wm_commit_maximize(1, &before) == 0, "commit restore");
        CHECK(wm_get(1, &wi) == 0 && wi.maximized == 0 && wi.x == 100 && wi.w == 400,
              "restore clears the flag and the rect");
        /* Plain setter: on then off; the saved rect is not consulted. */
        CHECK(wm_set_maximized(1, 1) == 0 && wm_get(1, &wi) == 0 && wi.maximized == 1,
              "setter on");
        CHECK(wm_set_maximized(1, 0) == 0 && wm_get(1, &wi) == 0 && wi.maximized == 0,
              "setter off");
        CHECK(wm_maximize_target(9, &tx, &ty, &tw, &th) == -1, "max target bad id");
        CHECK(wm_maximize_target(0, &tx, &ty, &tw, &th) == -1, "max target unused");
        CHECK(wm_commit_maximize(1, NULL) == -1, "commit null before");
    }

    /* The console (id 9) shares the window model but not the surface cap:
     * its client is a 640x400 backing store in the desktop surface, so it
     * is the one window allowed past WM_MAX_W/H - and it still may not
     * cover the taskbar or leave the frame. */
    reset();
    CHECK(wm_create(WM_CONSOLE_ID, 13, 16, 646, 427) == 0, "console create");
    CHECK(wm_get(WM_CONSOLE_ID, &wi) == 0 && wi.w == 646 && wi.h == 427,
          "console keeps its size");
    CHECK(wm_move(WM_CONSOLE_ID, 100, 100) == 0, "console move");
    CHECK(wm_move(WM_CONSOLE_ID, 100, 150) == -1, "console cannot cover taskbar");
    CHECK(wm_move(WM_CONSOLE_ID, 155, 100) == -1, "console cannot leave the frame");
    CHECK(wm_get(WM_CONSOLE_ID, &wi) == 0 && wi.x == 100 && wi.y == 100,
          "rejected console moves leave the rect");
    CHECK(wm_destroy(WM_CONSOLE_ID) == 0, "console destroy");

    /* Titles: "Window N" until the owner names the window, four bytes at a
     * time, and a short final chunk truncates instead of leaving the old
     * tail behind. */
    reset();
    CHECK(wm_create(1, 10, 10, 100, 100) == 0, "title create");
    CHECK(wm_get(1, &wi) == 0 && wi.title[0] == 'W' && wi.title[6] == ' ' && wi.title[7] == '1',
          "default title");
    CHECK(wm_set_title(1, 0, 0x006C6946u) == 0, "title chunk 1"); /* "Fil" */
    CHECK(wm_set_title(1, 3, 0x00007365u) == 0, "title chunk 2"); /* "es" */
    CHECK(wm_get(1, &wi) == 0 && wi.title[0] == 'F' && wi.title[4] == 's' && wi.title[5] == '\0',
          "title assembled");
    CHECK(wm_set_title(1, 0, 0x006E6F4Du) == 0, "title shorter"); /* "Mon" */
    CHECK(wm_get(1, &wi) == 0 && wi.title[2] == 'n' && wi.title[3] == '\0', "short chunk truncates");
    CHECK(wm_set_title(9, 0, 'x') == -1, "title bad id");
    CHECK(wm_set_title(1, WM_TITLE_MAX - 1, 'x') == -1, "title offset out of range");

    /* Minimize hides the window from hit-testing, painting and the active
     * set, but keeps the record so the taskbar can restore it. */
    reset();
    CHECK(wm_create(0, 0, 20, 40, 48) == 0, "min create 0");
    CHECK(wm_create(1, 10, 30, 40, 48) == 0, "min create 1");
    CHECK(wm_active() == 1, "top window active");
    CHECK(wm_minimize(1) == 0, "minimize 1");
    CHECK(wm_minimized(1) == 1, "minimized flag");
    CHECK(wm_hit(20, 40) == 0, "minimized window not hit");
    CHECK(wm_order(order, WM_N) == 1 && order[0] == 0, "minimized not painted");
    CHECK(wm_compose() == 1, "minimized not composed");
    CHECK(wm_active() == 0, "active falls to the next window");
    CHECK(wm_restore(1) == 0, "restore 1");
    CHECK(wm_minimized(1) == 0, "restored flag");
    CHECK(wm_active() == 1, "restored window is active");
    CHECK(wm_minimize(9) == -1, "minimize bad id");
    CHECK(wm_restore(9) == -1, "restore bad id");

    /* Focus: the keyboard owner, separate from z-order. A new window takes
     * it, a click can move it to a window that is NOT on top, an invalid id
     * is refused, and a window that goes away or is minimized hands focus to
     * the next topmost window (never to a dead slot). */
    reset();
    CHECK(wm_create(0, 0, 20, 40, 48) == 0, "focus create 0");
    CHECK(wm_focused() == 0, "new window takes focus");
    CHECK(wm_create(1, 10, 30, 40, 48) == 0, "focus create 1");
    CHECK(wm_focused() == 1 && wm_active() == 1, "second window focuses");
    CHECK(wm_set_focus(0) == 0, "focus a lower window");
    CHECK(wm_focused() == 0, "focus moved off the top window");
    CHECK(wm_active() == 1, "z-order did NOT change with focus");
    CHECK(wm_set_focus(2) == -1, "focus an unused slot is refused");
    CHECK(wm_set_focus(9) == -1 && wm_focused() == 0, "focus out of range keeps the old owner");
    CHECK(wm_minimize(0) == 0, "minimize the focused window");
    CHECK(wm_focused() == 1, "focus falls to the next window");
    CHECK(wm_destroy(1) == 0, "destroy the focused window");
    CHECK(wm_focused() == -1, "no windows left: the desktop owns the keyboard");
    CHECK(wm_set_focus(-1) == 0 && wm_focused() == -1, "clearing focus is idempotent");
    /* A minimized window cannot be focused without being restored: the
     * caption band and the key path must never point at something invisible. */
    CHECK(wm_create(2, 0, 20, 40, 48) == 0, "focus create 2");
    CHECK(wm_minimize(2) == 0 && wm_focused() == -1, "minimized window holds no focus");
    CHECK(wm_set_focus(2) == 0 && wm_focused() == 2 && wm_minimized(2) == 0,
          "focusing restores");

    /* Ownership: a client window records its creator, allocation skips the
     * console, and a recycled tid's stale windows can be reaped by owner. */
    reset();
    CHECK(wm_owner(0) == (int)WM_OWNER_NONE, "unused id has no owner");
    CHECK(wm_alloc_id() == 0, "first free client id is 0");
    CHECK(wm_create_owned(0, 0, 20, 40, 48, 11) == 0, "client create");
    CHECK(wm_owner(0) == 11, "client window records its tid");
    CHECK(wm_alloc_id() == 1, "allocation skips a used slot");
    CHECK(wm_create_owned(1, 10, 20, 40, 48, 0) == 0, "second client create");
    CHECK(wm_owner(0) == 11 && wm_owner(1) == 0, "owners are per window");
    CHECK(wm_destroy_owned(11) == 1 && wm_owner(0) == (int)WM_OWNER_NONE,
          "reap by owner removes only that tid's windows");
    CHECK(wm_owner(1) == 0, "another owner survives the reap");
    /* A recycled compartment creates its new window before the spawn call
     * returns, so the create path reaps by owner *except* the new window
     * instead of destroying by tid and racing the child. */
    reset();
    CHECK(wm_create_owned(0, 0, 20, 40, 48, 11) == 0, "stale client window");
    CHECK(wm_create_owned(2, 10, 20, 40, 48, 11) == 0, "new window, same tid");
    CHECK(wm_destroy_owned_except(11, 2) == 1 && wm_owner(0) == (int)WM_OWNER_NONE,
          "create reaps the recycled tid's older window");
    CHECK(wm_owner(2) == 11, "the window being created survives the reap");
    /* Every surface slot taken: no client id left, and the console (which
     * has no surface) is never handed to an app. */
    reset();
    for (uint32_t i = 0; i < (uint32_t)WM_N; i++)
    {
        if (i == (uint32_t)WM_CONSOLE_ID)
            continue;
        CHECK(wm_create(i, 0, 20, 40, 48) == 0, "fill the desktop");
    }
    CHECK(wm_alloc_id() == -1, "no free client id when every slot is used");
    reset();
    CHECK(wm_alloc_id() == 0, "allocation recovers after destroy");

    if (failures == 0)
        printf("PASS: compositor\n");
    else
        printf("FAIL: compositor (%d)\n", failures);
    return failures ? 1 : 0;
}
