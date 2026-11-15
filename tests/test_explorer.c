/* tests/test_explorer.c - KATs for userspace/gui/explorer.h.
 *
 * The model is the interesting part of My Computer and the Recycle Bin:
 * which entries a folder lists, what a delete hides, what a restore brings
 * back and what an emptied bin must never resurrect. It is pure, so it is
 * checked here instead of on a framebuffer.
 */
#include <stdio.h>
#include <string.h>
#include "../userspace/gui/chrome.h"
#include "../userspace/gui/explorer.h"
#include "../userspace/gui/wm.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void) {
    ex_state_t st;
    char path[64];

    /* Fresh state: root, nothing deleted, nothing binned. */
    ex_init(&st);
    CHECK(st.folder == 0u && st.trash_n == 0u && st.hist_n == 0u);
    CHECK(ex_live(&st, 0) && ex_live(&st, 7));
    CHECK(ex_child_count(&st, 0) == 3);
    CHECK(ex_child_nth(&st, 0, 0) == 1);   /* Local Disk (C:) */
    CHECK(ex_child_nth(&st, 0, 1) == 2);   /* Shared Documents */
    CHECK(ex_child_nth(&st, 0, 2) == 3);   /* CD Drive (D:) */
    CHECK(ex_child_nth(&st, 0, 3) == (uint32_t)EX_NONE);
    CHECK(strcmp(ex_name(1), "Local Disk (C:)") == 0);

    /* Path spelling: root first, backslash between levels. */
    CHECK(ex_path(&st, path, sizeof(path)) == 11u);
    CHECK(strcmp(path, "My Computer") == 0);
    ex_goto(&st, 1);
    CHECK(st.folder == 1u && st.hist_n == 1u);
    ex_path(&st, path, sizeof(path));
    CHECK(strcmp(path, "My Computer\\Local Disk (C:)") == 0);
    CHECK(ex_child_count(&st, 1) == 5);
    CHECK(strcmp(ex_name(ex_child_nth(&st, 1, 0)), "Documents and Settings") == 0);
    /* A file is not a folder: navigating into one is refused. */
    ex_goto(&st, 7);
    CHECK(st.folder == 1u && st.hist_n == 1u);

    /* Back / up: Back pops the history, Up walks to the parent, and the
     * root has no parent so Up is a no-op there. */
    ex_back(&st);
    CHECK(st.folder == 0u && st.hist_n == 0u && !ex_can_back(&st));
    CHECK(!ex_can_up(&st));
    ex_up(&st);
    CHECK(st.folder == 0u);
    ex_goto(&st, 2);
    CHECK(st.folder == 2u && ex_can_up(&st));
    ex_up(&st);
    CHECK(st.folder == 0u);

    /* Delete a file: it leaves the folder listing and enters the bin. */
    ex_goto(&st, 1);
    CHECK(ex_delete(&st, 7) == 1);
    CHECK(!ex_live(&st, 7));
    CHECK(ex_child_count(&st, 1) == 4);
    CHECK(ex_trash_count(&st) == 1u && ex_trash_at(&st, 0) == 7u);
    /* Deleting it twice is a no-op, not a duplicate entry. */
    CHECK(ex_delete(&st, 7) == 0);
    CHECK(ex_trash_count(&st) == 1u);

    /* Restore returns it to the same row order. */
    CHECK(ex_restore(&st, 0) == 7u);
    CHECK(ex_live(&st, 7) && ex_trash_count(&st) == 0u);
    CHECK(ex_child_count(&st, 1) == 5);
    CHECK(ex_child_nth(&st, 1, 3) == 7u);

    /* Deleting a FOLDER hides its whole subtree without walking it. */
    CHECK(ex_delete(&st, 6) == 1); /* WINDOWS */
    CHECK(!ex_live(&st, 6));
    CHECK(!ex_live(&st, 9) && !ex_live(&st, 10)); /* moonsh, gui */
    CHECK(ex_child_count(&st, 1) == 4);
    /* Restoring the folder brings the children back with it. */
    CHECK(ex_restore(&st, 0) == 6u);
    CHECK(ex_live(&st, 9) && ex_live(&st, 10));

    /* A drive and the root are not deletable: the explorer would have
     * nowhere to stand. */
    CHECK(ex_delete(&st, 0) == 0);
    CHECK(ex_delete(&st, 1) == 0);
    CHECK(ex_delete(&st, 99) == 0);
    CHECK(ex_trash_count(&st) == 0u);

    /* Emptying the bin purges: restore can never bring a purged node back,
     * and the listing stays short. */
    CHECK(ex_delete(&st, 8) == 1); /* moonlight.log */
    ex_empty_trash(&st);
    CHECK(ex_trash_count(&st) == 0u);
    CHECK(ex_purged(&st, 8) && !ex_live(&st, 8));
    CHECK(ex_restore(&st, 0) == (uint32_t)EX_NONE);
    CHECK(ex_child_count(&st, 1) == 4);

    /* A second bin session starts clean. */
    ex_init(&st);
    CHECK(ex_live(&st, 8) && !ex_purged(&st, 8));

    /* Delete greys out where the model refuses the node: the toolbar and
     * ex_delete() read one predicate, so a drive can never offer a Delete
     * that silently does nothing. */
    {
        ex_state_t d;
        ex_init(&d);
        CHECK(ex_deletable(0u) == 0); /* the root */
        CHECK(ex_deletable(1u) == 0); /* a drive */
        CHECK(ex_deletable(2u) == 1); /* a folder */
        CHECK(ex_deletable(7u) == 1); /* a file */
        CHECK(ex_deletable((uint32_t)EX_NODES) == 0);
        CHECK(ex_delete(&d, 1u) == 0 && ex_trash_count(&d) == 0u);
    }

    /* ---- geometry ---------------------------------------------------- *
     * One layout for both windows: every band is inside the client area and
     * every hit-test agrees with the band it names. */
    CHECK(EX_ROWS_Y == 64u);
    /* Whole rows only: the strip left above the status bar belongs to no
     * row, so a click there can never select an entry that is not drawn. */
    CHECK(EX_ROWS_Y + EX_ROWS_H <= EX_STATUS_Y);
    CHECK(EX_STATUS_Y + EX_STATUS_H == EX_CLIENT_H);
    CHECK(EX_ROWS == 6u);
    CHECK(ex_row_at(EX_ROWS_Y) == 0);
    CHECK(ex_row_at(EX_ROWS_Y + EX_ROW_H - 1u) == 0);
    CHECK(ex_row_at(EX_ROWS_Y + EX_ROWS_H - 1u) == EX_ROWS - 1);
    CHECK(ex_row_at(EX_ROWS_Y - 1u) == -1);          /* address strip */
    CHECK(ex_row_at(EX_ROWS_Y + EX_ROWS_H) == -1);   /* status bar */

    /* Toolbar buttons: three cells, flush at x=4, gaps are dead. */
    CHECK(EX_BTN_N == 3 && ex_btn_x(0) == 4u && ex_btn_x(1) == 64u && ex_btn_x(2) == 124u);
    CHECK(ex_btn_at(4u, EX_BTN_Y) == 0);
    CHECK(ex_btn_at(59u, EX_BTN_Y + EX_BTN_H - 1u) == 0);
    CHECK(ex_btn_at(60u, EX_BTN_Y) == -1); /* gap before Up */
    CHECK(ex_btn_at(64u, EX_BTN_Y) == 1);
    CHECK(ex_btn_at(124u, EX_BTN_Y) == 2);
    CHECK(ex_btn_at(180u, EX_BTN_Y) == -1);
    CHECK(ex_btn_at(4u, EX_BTN_Y - 1u) == -1);
    CHECK(ex_btn_at(4u, EX_BTN_Y + EX_BTN_H) == -1);
    CHECK(ex_btn_x(EX_BTN_N - 1) + EX_BTN_W <= EX_CLIENT_W);

    /* Recycle Bin: no address strip, so its rows start earlier. */
    CHECK(TR_ROWS_Y == 44u);
    CHECK(TR_ROWS_Y + TR_ROWS_H <= TR_STATUS_Y);
    CHECK(TR_STATUS_Y + EX_STATUS_H == TR_CLIENT_H);
    CHECK(TR_ROWS == 5u);
    CHECK(tr_row_at(TR_ROWS_Y) == 0);
    CHECK(tr_row_at(TR_ROWS_Y - 1u) == -1);
    CHECK(tr_row_at(TR_ROWS_Y + TR_ROWS_H) == -1);
    CHECK(tr_btn_at(4u, EX_BTN_Y) == TR_BTN_RESTORE);
    CHECK(tr_btn_at(tr_btn_x(TR_BTN_EMPTY), EX_BTN_Y) == TR_BTN_EMPTY);
    CHECK(tr_btn_x(TR_BTN_EMPTY) + TR_BTN_W <= TR_CLIENT_W);

    /* The windows must fit a WM surface and the work area (the painter
     * static-asserts this too; pinning it here catches a size edit). */
    CHECK(EX_CLIENT_W + 2u * (uint32_t)CHROME_BORDER <= WM_MAX_W);
    CHECK(TR_CLIENT_W + 2u * (uint32_t)CHROME_BORDER <= WM_MAX_W);
    CHECK(EX_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER <= CHROME_WORK_H);
    CHECK(TR_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER <= CHROME_WORK_H);

    /* Keyboard navigation: clamp at both ends (no wrap), Up/Down with no
     * selection selects the first row, Home/End jump, and an empty list has
     * nothing to navigate. This is what the focused window runs per key. */
    CHECK(ex_nav_step(-1, 3u, EX_NAV_DOWN) == 0);
    CHECK(ex_nav_step(-1, 3u, EX_NAV_UP) == 0);
    CHECK(ex_nav_step(-1, 3u, EX_NAV_END) == 2);
    CHECK(ex_nav_step(-1, 3u, EX_NAV_HOME) == 0);
    CHECK(ex_nav_step(0, 3u, EX_NAV_UP) == 0);      /* top stays put */
    CHECK(ex_nav_step(1, 3u, EX_NAV_UP) == 0);
    CHECK(ex_nav_step(1, 3u, EX_NAV_DOWN) == 2);
    CHECK(ex_nav_step(2, 3u, EX_NAV_DOWN) == 2);    /* bottom stays put */
    CHECK(ex_nav_step(2, 3u, EX_NAV_HOME) == 0);
    CHECK(ex_nav_step(0, 3u, EX_NAV_END) == 2);
    CHECK(ex_nav_step(0, 0u, EX_NAV_DOWN) == -1);   /* empty list */
    CHECK(ex_nav_step(5, 3u, EX_NAV_DOWN) == 0);    /* stale selection: as if none */
    CHECK(ex_nav_step(5, 3u, EX_NAV_UP) == 0);
    CHECK(ex_nav_step(5, 3u, 99u) == -1);            /* stale + unknown stays unselected */
    CHECK(ex_nav_step(1, 3u, 99u) == 1);            /* unknown action: unchanged */
    CHECK(ex_nav_step(-1, 3u, 99u) == -1);

    printf("PASS: test_explorer\n");
    return 0;
}
