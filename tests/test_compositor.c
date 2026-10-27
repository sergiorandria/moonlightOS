/* tests/test_compositor.c — window layout / occlusion math (host only).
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

int main(void)
{
    printf("=== test_compositor ===\n");

    CHECK(wm_compose() == 0, "empty");
    CHECK(wm_create(0, 0, 20, 40, 30) == 0, "create 0");
    CHECK(wm_compose() == 1, "one visible");
    CHECK(wm_compose_stub() == wm_compose(), "legacy alias");

    /* Identical rect on top fully hides the older window. */
    CHECK(wm_create(1, 0, 20, 40, 30) == 0, "create 1");
    CHECK(wm_compose() == 1, "exact overlap hides lower");

    /* A small window above leaves the middle window partly visible. */
    CHECK(wm_create(2, 10, 20, 10, 10) == 0, "create 2");
    CHECK(wm_compose() == 2, "partial occlusion keeps both");

    /* Removing the full cover exposes the bottom window again. */
    CHECK(wm_destroy(1) == 0, "destroy 1");
    CHECK(wm_compose() == 2, "destroy exposes lower");

    /* A new full-frame window covers everything below it. */
    CHECK(wm_create(3, 0, 20, 40, 30) == 0, "create 3");
    CHECK(wm_compose() == 1, "top window covers all");

    /* Destroy and recreate: z-order is fresh, slot is reusable. */
    CHECK(wm_destroy(3) == 0, "destroy 3");
    CHECK(wm_compose() == 2, "uncovered again");
    CHECK(wm_create(3, 0, 20, 40, 30) == 0, "recreate 3");
    CHECK(wm_compose() == 1, "recreated on top");

    /* Union coverage: two adjacent windows together hide a lower one,
     * though neither hides it alone. */
    CHECK(wm_destroy(0) == 0 && wm_destroy(2) == 0 && wm_destroy(3) == 0,
          "reset");
    CHECK(wm_create(0, 0, 20, 40, 30) == 0, "union base");
    CHECK(wm_create(1, 0, 20, 20, 30) == 0, "union left");
    CHECK(wm_create(2, 20, 20, 20, 30) == 0, "union right");
    CHECK(wm_compose() == 2, "union hides base");

    /* Validation fails closed. */
    CHECK(wm_create(0, 0, 20, 40, 30) == -1, "duplicate id");
    CHECK(wm_create(3, 0, 0, 40, 30) == -1, "chrome row rejected");
    CHECK(wm_create(3, 0, 20, 0, 30) == -1, "zero width rejected");
    CHECK(wm_create(3, 790, 20, 20, 30) == -1, "off-frame rejected");
    CHECK(wm_create(4, 0, 20, 10, 10) == -1, "id out of range");
    CHECK(wm_destroy(3) == -1, "destroy unused");
    CHECK(wm_destroy(9) == -1, "destroy bad id");

    if (failures == 0)
        printf("PASS: compositor\n");
    else
        printf("FAIL: compositor (%d)\n", failures);
    return failures ? 1 : 0;
}
