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
    wm_info_t order[WM_N];

    printf("=== test_compositor ===\n");

    CHECK(wm_compose() == 0, "empty");
    CHECK(wm_create(0, 0, 20, 40, 40) == 0, "create 0");
    CHECK(wm_compose() == 1, "one visible");
    CHECK(wm_compose_stub() == wm_compose(), "legacy alias");

    /* Identical rect on top fully hides the older window. */
    CHECK(wm_create(1, 0, 20, 40, 40) == 0, "create 1");
    CHECK(wm_compose() == 1, "exact overlap hides lower");

    /* A small window above leaves the middle window partly visible. */
    CHECK(wm_create(2, 10, 20, 20, 40) == 0, "create 2");
    CHECK(wm_compose() == 2, "partial occlusion keeps both");

    /* Removing the full cover exposes the bottom window again. */
    CHECK(wm_destroy(1) == 0, "destroy 1");
    CHECK(wm_compose() == 2, "destroy exposes lower");

    /* A new full-frame window covers everything below it. */
    CHECK(wm_create(3, 0, 20, 40, 40) == 0, "create 3");
    CHECK(wm_compose() == 1, "top window covers all");

    /* Destroy and recreate: z-order is fresh, slot is reusable. */
    CHECK(wm_destroy(3) == 0, "destroy 3");
    CHECK(wm_compose() == 2, "uncovered again");
    CHECK(wm_create(3, 0, 20, 40, 40) == 0, "recreate 3");
    CHECK(wm_compose() == 1, "recreated on top");

    /* Union coverage: two adjacent windows together hide a lower one,
     * though neither hides it alone. */
    reset();
    CHECK(wm_create(0, 0, 20, 40, 40) == 0, "union base");
    CHECK(wm_create(1, 0, 20, 20, 40) == 0, "union left");
    CHECK(wm_create(2, 20, 20, 20, 40) == 0, "union right");
    CHECK(wm_compose() == 2, "union hides base");

    /* Validation fails closed. */
    CHECK(wm_create(0, 0, 20, 40, 40) == -1, "duplicate id");
    CHECK(wm_create(3, 0, 0, 40, 40) == -1, "chrome row rejected");
    CHECK(wm_create(3, 0, 20, 0, 40) == -1, "zero width rejected");
    CHECK(wm_create(3, 790, 20, 40, 40) == -1, "off-frame rejected");
    CHECK(wm_create(4, 0, 20, 40, 40) == -1, "id out of range");
    CHECK(wm_destroy(3) == -1, "destroy unused");
    CHECK(wm_destroy(9) == -1, "destroy bad id");

    /* wm_get copies the stored outer rect. */
    reset();
    CHECK(wm_create(2, 100, 50, 300, 200) == 0, "get create");
    CHECK(wm_get(2, &wi) == 0, "get ok");
    CHECK(wi.id == 2 && wi.x == 100 && wi.y == 50 && wi.w == 300 && wi.h == 200,
          "get values");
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
    CHECK(order[0].id == 3 && order[1].id == 2, "order after raise");
    CHECK(wm_order(order, 1) == 1, "order cap");
    CHECK(wm_order(NULL, WM_N) == 0, "order null");

    if (failures == 0)
        printf("PASS: compositor\n");
    else
        printf("FAIL: compositor (%d)\n", failures);
    return failures ? 1 : 0;
}
