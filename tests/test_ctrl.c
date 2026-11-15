/* tests/test_ctrl.c - child-control model (userspace/gui/ctrl.h).
 *
 * Build: gcc -Wall -Wextra -Werror -o /tmp/test_ctrl tests/test_ctrl.c && \
 *        /tmp/test_ctrl
 *
 * The model is pure, so every rule the display server relies on is pinned
 * here instead of in a screenshot: hit-testing order, Tab order, the
 * check/radio state machine and the WM_COMMAND id a press reports.
 */
#include <stdio.h>
#include <stdint.h>

#include "../userspace/gui/ctrl.h"

static int failures;
#define CHECK(cond, why) do { \
    if (!(cond)) { printf("FAIL: %s (line %d)\n", why, __LINE__); failures++; } \
} while (0)

int main(void)
{
    ctrl_list_t l;
    int a, b, c, d, i;

    printf("=== test_ctrl ===\n");

    ctrl_init(&l);
    CHECK(ctrl_count(&l) == 0, "empty list");
    CHECK(ctrl_hit(&l, 0, 0) == -1, "empty hit");
    CHECK(ctrl_focused(&l) == -1, "empty focus");
    CHECK(ctrl_focus_next(&l, 1) == -1, "empty tab");

    /* Two buttons side by side, one label and one disabled button. */
    a = ctrl_add(&l, CTRL_BUTTON, 10, 10, 10, 40, 20, "A");
    b = ctrl_add(&l, CTRL_BUTTON, 11, 60, 10, 40, 20, "B");
    c = ctrl_add(&l, CTRL_STATIC, 12, 10, 40, 90, 10, "label");
    d = ctrl_add(&l, CTRL_BUTTON, 13, 10, 60, 40, 20, "D");
    CHECK(a == 0 && b == 1 && c == 2 && d == 3, "add order");
    CHECK(ctrl_count(&l) == 4, "count after add");

    /* Boundary-exact hit tests: first and last pixel in, one past out. */
    CHECK(ctrl_hit(&l, 10, 10) == 0, "top-left pixel");
    CHECK(ctrl_hit(&l, 49, 29) == 0, "bottom-right pixel");
    CHECK(ctrl_hit(&l, 50, 10) == -1, "gap after A");
    CHECK(ctrl_hit(&l, 60, 10) == 1, "B start");
    CHECK(ctrl_hit(&l, 9, 10) == -1, "left of A");
    CHECK(ctrl_hit(&l, 10, 30) == -1, "below A");
    CHECK(ctrl_hit(&l, 20, 45) == -1, "static is pointer-transparent");

    /* A later control wins an overlap (higher z-order). */
    i = ctrl_add(&l, CTRL_BUTTON, 14, 0, 0, 100, 100, "cover");
    CHECK(i == 4, "cover added");
    CHECK(ctrl_hit(&l, 20, 15) == 4, "later control wins overlap");
    CHECK(ctrl_hit(&l, 70, 15) == 4, "cover covers B too");

    /* Focus skips labels and disabled controls, and wraps both ways. */
    ctrl_set_down(&l, 3, 1);
    l.c[d].flags = (uint8_t)(l.c[d].flags | (uint8_t)CTRL_F_DISABLED);
    CHECK(ctrl_focused(&l) == -1, "no focus yet");
    CHECK(ctrl_focus(&l, c) == -1, "label cannot focus");
    CHECK(ctrl_focus(&l, a) == a, "focus A");
    CHECK(ctrl_focused(&l) == a, "A focused");
    CHECK((l.c[a].flags & CTRL_F_FOCUS) != 0, "A focus bit");
    CHECK((l.c[b].flags & CTRL_F_FOCUS) == 0, "only one focus bit");
    CHECK(ctrl_focus_next(&l, 1) == b, "Tab A->B (skips label)");
    i = ctrl_focus_next(&l, 1);
    CHECK(i == 4, "Tab B->cover (skips disabled D)");
    CHECK(ctrl_focus_next(&l, 1) == a, "Tab wraps to A");
    CHECK(ctrl_focus_next(&l, -1) == 4, "Shift+Tab wraps back");
    CHECK(ctrl_focus_next(&l, -1) == b, "Shift+Tab to B");

    /* Disabled controls are invisible to the pointer as well as the Tab
     * order (a real WS_DISABLED child). A fresh list keeps the full-frame
     * cover control above from answering instead. */
    {
        ctrl_list_t g;
        ctrl_init(&g);
        i = ctrl_add(&g, CTRL_BUTTON, 30, 10, 10, 40, 20, "off");
        CHECK(i == 0, "disabled fixture added");
        g.c[i].flags = (uint8_t)(g.c[i].flags | (uint8_t)CTRL_F_DISABLED);
        CHECK(ctrl_hit(&g, 20, 15) == -1, "disabled is pointer-transparent");
        CHECK(ctrl_focus(&g, i) == -1, "disabled cannot focus");
        CHECK(ctrl_activate(&g, i) == -1, "disabled cannot activate");
    }

    /* WM_COMMAND: a push button reports its id, a check box toggles, a
     * radio turns the previous one off. */
    CHECK(ctrl_activate(&l, a) == 10, "button id");
    CHECK(ctrl_activate(&l, c) == -1, "label activate is -1");
    CHECK(ctrl_activate(&l, d) == -1, "disabled activate is -1");
    {
        int chk = ctrl_add(&l, CTRL_CHECK, 20, 120, 10, 60, 18, "check");
        int r1 = ctrl_add(&l, CTRL_RADIO, 21, 120, 40, 60, 18, "one");
        int r2 = ctrl_add(&l, CTRL_RADIO, 22, 120, 60, 60, 18, "two");
        CHECK(chk >= 0 && r1 >= 0 && r2 >= 0, "stateful controls added");
        CHECK(ctrl_activate(&l, chk) == 20, "check id");
        CHECK((l.c[chk].flags & CTRL_F_CHECK) != 0, "check on");
        CHECK(ctrl_activate(&l, chk) == 20, "check id again");
        CHECK((l.c[chk].flags & CTRL_F_CHECK) == 0, "check off");
        CHECK(ctrl_activate(&l, r1) == 21, "radio one id");
        CHECK((l.c[r1].flags & CTRL_F_CHECK) != 0, "radio one on");
        CHECK(ctrl_activate(&l, r2) == 22, "radio two id");
        CHECK((l.c[r2].flags & CTRL_F_CHECK) != 0, "radio two on");
        CHECK((l.c[r1].flags & CTRL_F_CHECK) == 0, "radio one cleared");
    }

    /* Rejected additions never corrupt the list. */
    {
        ctrl_list_t f;
        int k;
        ctrl_init(&f);
        CHECK(ctrl_add(&f, CTRL_BUTTON, 1, 0, 0, 0, 10, "x") == -1, "zero width rejected");
        CHECK(ctrl_add(&f, CTRL_BUTTON, 1, 0, 0, 10, 0, "x") == -1, "zero height rejected");
        CHECK(ctrl_add(&f, CTRL_BUTTON, 1, -1, 0, 10, 10, "x") == -1, "negative x rejected");
        CHECK(ctrl_add(&f, CTRL_BUTTON, 1, 0, -1, 10, 10, "x") == -1, "negative y rejected");
        CHECK(ctrl_add(&f, 9, 1, 0, 0, 10, 10, "x") == -1, "unknown class rejected");
        CHECK(ctrl_count(&f) == 0, "rejects left the list empty");
        for (k = 0; k < CTRL_MAX; k++)
            CHECK(ctrl_add(&f, CTRL_BUTTON, (uint16_t)k, 0, 0, 1, 1, "x") == k, "fill list");
        CHECK(ctrl_add(&f, CTRL_BUTTON, 99, 0, 0, 1, 1, "x") == -1, "full list rejects");
        CHECK(ctrl_count(&f) == CTRL_MAX, "full list count");
    }

    if (failures)
    {
        printf("=== test_ctrl: %d FAILURE(S) ===\n", failures);
        return 1;
    }
    printf("=== test_ctrl: PASS ===\n");
    return 0;
}
