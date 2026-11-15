/* host-test.c - template for a pure model test.
 *
 * Build/run:
 *   gcc -Wall -Wextra -Werror -I . -o /tmp/test_model host-test.c && /tmp/test_model
 *
 * Replace the model include and the cases. Keep the shape: boundary-exact
 * checks, rejects that leave the model unchanged, full-table exhaustion, and a
 * focus/wrap test.
 */
#include <stdio.h>

#include "pure-model.h"

static int failures;

#define CHECK(cond, why) do { \
    if (!(cond)) { printf("FAIL: %s (line %d)\n", why, __LINE__); failures++; } \
} while (0)

int main(void)
{
    model_t m;
    int a, b, s, cover, i;

    printf("=== test_model ===\n");

    model_init(&m);
    CHECK(m.n == 0u, "empty model");
    CHECK(model_hit(&m, 0, 0) == -1, "empty hit");
    CHECK(model_focused(&m) == -1, "empty focus");
    CHECK(model_focus_next(&m, 1) == -1, "empty tab");

    a = model_add(&m, MODEL_BUTTON, 10u, 10, 10, 40, 20, "A");
    b = model_add(&m, MODEL_BUTTON, 11u, 60, 10, 40, 20, "B");
    s = model_add(&m, MODEL_STATIC, 12u, 10, 40, 90, 10, "label");
    CHECK(a == 0 && b == 1 && s == 2, "add order");

    /* Exact edges: first pixel and last pixel are inside, one past is not. */
    CHECK(model_hit(&m, 10, 10) == a, "top-left in");
    CHECK(model_hit(&m, 49, 29) == a, "bottom-right in");
    CHECK(model_hit(&m, 50, 10) == -1, "one past right");
    CHECK(model_hit(&m, 10, 30) == -1, "one past bottom");
    CHECK(model_hit(&m, 9, 10) == -1, "left of item");
    CHECK(model_hit(&m, 20, 45) == -1, "static is pointer-transparent");

    /* A later item wins an overlap. */
    cover = model_add(&m, MODEL_BUTTON, 13u, 0, 0, 100, 100, "cover");
    CHECK(cover == 3, "cover added");
    CHECK(model_hit(&m, 20, 15) == cover, "topmost wins");

    /* Rejections leave the list untouched. */
    {
        model_t f;
        model_init(&f);
        CHECK(model_add(&f, 9u, 1u, 0, 0, 10, 10, "x") == -1, "bad class");
        CHECK(model_add(&f, MODEL_BUTTON, 1u, -1, 0, 10, 10, "x") == -1, "negative x");
        CHECK(model_add(&f, MODEL_BUTTON, 1u, 0, 0, 0, 10, "x") == -1, "zero width");
        CHECK(f.n == 0u, "rejects leave empty");
        for (i = 0; i < MODEL_MAX; i++)
            CHECK(model_add(&f, MODEL_BUTTON, (uint16_t)i, 0, 0, 1, 1, "x") == i,
                  "fill table");
        CHECK(model_add(&f, MODEL_BUTTON, 99u, 0, 0, 1, 1, "x") == -1, "full rejects");
    }

    /* Keyboard: statics and disabled items are skipped, order wraps. */
    m.item[b].flags = (uint8_t)(m.item[b].flags | MODEL_F_DISABLED);
    CHECK(model_focus(&m, s) == -1, "static cannot focus");
    CHECK(model_focus(&m, a) == a, "focus A");
    CHECK(model_focused(&m) == a, "A focused");
    CHECK(model_focus_next(&m, 1) == cover, "Tab skips disabled B");
    CHECK(model_focus_next(&m, 1) == a, "Tab wraps");
    CHECK(model_focus_next(&m, -1) == cover, "Shift+Tab wraps back");

    /* Activation reports the caller id and refuses unfocusable items. */
    CHECK(model_activate(&m, a) == 10, "button id");
    CHECK(model_activate(&m, s) == -1, "static activate");
    CHECK(model_activate(&m, b) == -1, "disabled activate");

    if (failures)
    {
        printf("=== test_model: %d FAILURE(S) ===\n", failures);
        return 1;
    }
    printf("=== test_model: PASS ===\n");
    return 0;
}
