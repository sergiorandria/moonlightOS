/* tests/test_explorer.c - KATs for userspace/gui/explorer.h.
 *
 * The model is the interesting part of File System and Trash: which entries
 * a directory lists, what a delete hides, what a restore brings back and what
 * an emptied bin must never resurrect. It is pure, so it is checked here
 * instead of on a framebuffer.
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
    CHECK(ex_child_count(&st, 0) == 6);
    CHECK(ex_child_nth(&st, 0, 0) == 1);   /* bin */
    CHECK(ex_child_nth(&st, 0, 1) == 2);   /* etc */
    CHECK(ex_child_nth(&st, 0, 5) == 6);   /* usr */
    CHECK(ex_child_nth(&st, 0, 6) == (uint32_t)EX_NONE);
    CHECK(strcmp(ex_name(1), "bin") == 0);
    CHECK(ex_kind(0) == (uint8_t)EX_KIND_ROOT);

    /* Path spelling is the Linux one: "/" at the root, "/bin" below it. */
    CHECK(ex_path(&st, path, sizeof(path)) == 1u);
    CHECK(strcmp(path, "/") == 0);
    ex_goto(&st, 1);
    CHECK(st.folder == 1u && st.hist_n == 1u);
    CHECK(ex_path(&st, path, sizeof(path)) == 4u);
    CHECK(strcmp(path, "/bin") == 0);
    CHECK(ex_child_count(&st, 1) == 2);
    CHECK(strcmp(ex_name(ex_child_nth(&st, 1, 0)), "moonsh") == 0);
    /* A file is not a directory: navigating into one is refused. */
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

    /* Delete a file: it leaves the directory listing and enters the bin. */
    ex_goto(&st, 1);
    CHECK(ex_delete(&st, 7) == 1);
    CHECK(!ex_live(&st, 7));
    CHECK(ex_child_count(&st, 1) == 1);
    CHECK(ex_trash_count(&st) == 1u && ex_trash_at(&st, 0) == 7u);
    /* Deleting it twice is a no-op, not a duplicate entry. */
    CHECK(ex_delete(&st, 7) == 0);
    CHECK(ex_trash_count(&st) == 1u);

    /* Restore returns it to the same row order. */
    CHECK(ex_restore(&st, 0) == 7u);
    CHECK(ex_live(&st, 7) && ex_trash_count(&st) == 0u);
    CHECK(ex_child_count(&st, 1) == 2);
    CHECK(ex_child_nth(&st, 1, 0) == 7u);

    /* Deleting a DIRECTORY hides its whole subtree without walking it. */
    ex_goto(&st, 0);
    CHECK(ex_delete(&st, 2) == 1); /* etc */
    CHECK(!ex_live(&st, 2));
    CHECK(!ex_live(&st, 9) && !ex_live(&st, 10)); /* passwd, motd */
    CHECK(ex_child_count(&st, 0) == 5);
    /* Restoring the directory brings the children back with it. */
    CHECK(ex_restore(&st, 0) == 2u);
    CHECK(ex_live(&st, 9) && ex_live(&st, 10));

    /* The root is not deletable: the explorer would have nowhere to stand.
     * Unlike the old drive-letter model, every non-root directory is a real
     * directory here, so bin/etc are deletable like any other. */
    CHECK(ex_delete(&st, 0) == 0);
    CHECK(ex_delete(&st, 99) == 0);
    CHECK(ex_trash_count(&st) == 0u);

    /* Emptying the bin purges: restore can never bring a purged node back,
     * and the listing stays short. */
    CHECK(ex_delete(&st, 8) == 1); /* ls */
    ex_empty_trash(&st);
    CHECK(ex_trash_count(&st) == 0u);
    CHECK(ex_purged(&st, 8) && !ex_live(&st, 8));
    CHECK(ex_restore(&st, 0) == (uint32_t)EX_NONE);
    CHECK(ex_child_count(&st, 1) == 1);

    /* A second bin session starts clean. */
    ex_init(&st);
    CHECK(ex_live(&st, 8) && !ex_purged(&st, 8));

    /* Delete greys out where the model refuses the node: the toolbar and
     * ex_delete() read one predicate, so the root can never offer a Delete
     * that silently does nothing. */
    {
        ex_state_t d;
        ex_init(&d);
        CHECK(ex_deletable(0u) == 0); /* the root */
        CHECK(ex_deletable(1u) == 1); /* a directory */
        CHECK(ex_deletable(2u) == 1); /* a directory */
        CHECK(ex_deletable(7u) == 1); /* a file */
        CHECK(ex_deletable((uint32_t)EX_NODES) == 0);
        CHECK(ex_delete(&d, 0u) == 0 && ex_trash_count(&d) == 0u);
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

    /* Dynamic rows: at the default client the count is EX_ROWS; a taller
     * client fits whole rows by the same arithmetic, and a hit below the
     * last whole row (the slack above the status bar) selects nothing. */
    CHECK(ex_status_y(EX_CLIENT_H) == EX_STATUS_Y);
    CHECK(ex_rows(EX_CLIENT_H) == EX_ROWS);
    CHECK(ex_rows(EX_CLIENT_H + EX_ROW_H) == EX_ROWS + 1u);
    CHECK(ex_rows(EX_CLIENT_H + 1u) == EX_ROWS + 1u); /* the default slack is 19px */
    CHECK(ex_row_at_client(EX_ROWS_Y, EX_CLIENT_H) == 0);
    CHECK(ex_row_at_client(EX_ROWS_Y + EX_ROWS_H - 1u, EX_CLIENT_H) == (int)EX_ROWS - 1);
    CHECK(ex_row_at_client(EX_STATUS_Y - 1u, EX_CLIENT_H + 40u) >= 0);
    CHECK(ex_row_at_client(EX_ROWS_Y + ex_rows(EX_CLIENT_H + 40u) * EX_ROW_H,
                           EX_CLIENT_H + 40u) == -1); /* slack band */
    CHECK(ex_row_at_client(EX_ROWS_Y - 1u, EX_CLIENT_H) == -1);
    CHECK(ex_rows(EX_STATUS_H) == 0u); /* degenerate client: no rows */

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
    /* Dynamic Trash rows, same rule as File System. */
    CHECK(tr_status_y(TR_CLIENT_H) == TR_STATUS_Y);
    CHECK(tr_rows(TR_CLIENT_H) == TR_ROWS);
    CHECK(tr_rows(TR_CLIENT_H + 2u * EX_ROW_H) == TR_ROWS + 2u);
    CHECK(tr_row_at_client(TR_ROWS_Y, TR_CLIENT_H) == 0);
    CHECK(tr_row_at_client(TR_ROWS_Y + tr_rows(TR_CLIENT_H) * EX_ROW_H, TR_CLIENT_H) == -1);
    CHECK(tr_row_at_client(TR_ROWS_Y - 1u, TR_CLIENT_H) == -1);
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

    /* Row text and art are shared by the app and the hosted fallback, so pin
     * them where the model is tested: the type column is derived from the
     * name, and a folder and a file pick different icons. */
    CHECK(strcmp(ex_type_name(0u), "Directory") == 0);  /* "/" */
    CHECK(strcmp(ex_type_name(1u), "Directory") == 0);  /* bin/ */
    CHECK(strcmp(ex_type_name(10u), "File") == 0);      /* motd */
    CHECK(strcmp(ex_type_name(7u), "File") == 0);       /* moonsh */
    CHECK(ex_icon_art(1u) == icon_folder);
    CHECK(ex_icon_art(7u) == icon_file);
    CHECK(EX_ROLE_FILES != EX_ROLE_TRASH);
    /* Both defaults must sit inside the desktop; the two windows may
     * overlap (the raised one wins), but never hang off the screen. */
    CHECK(EX_WIN_X + EX_CLIENT_W + 2u * (uint32_t)CHROME_BORDER <= (uint32_t)GUI_W);
    CHECK(EX_WIN_Y + EX_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER <=
          (uint32_t)CHROME_WORK_H);
    CHECK(TR_WIN_X + TR_CLIENT_W + 2u * (uint32_t)CHROME_BORDER <= (uint32_t)GUI_W);
    CHECK(TR_WIN_Y + TR_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER <=
          (uint32_t)CHROME_WORK_H);

    printf("PASS: test_explorer\n");
    return 0;
}
