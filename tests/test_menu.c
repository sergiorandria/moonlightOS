/* tests/test_menu.c - window menu model (userspace/gui/menu.h).
 *
 * Build: gcc -Wall -Wextra -Werror -o /tmp/test_menu tests/test_menu.c && \
 *        /tmp/test_menu
 *
 * The server's menu paint code, its hit tests and the app-side wire
 * packing all read this header, so every rule they share is pinned here:
 * record packing, counts, title columns, popup geometry/clamping, the
 * mnemonic scan and keyboard order.
 */
#include <stdio.h>
#include <stdint.h>

#include "../userspace/gui/menu.h"

static int failures;
#define CHECK(cond, why) do { \
    if (!(cond)) { printf("FAIL: %s (line %d)\n", why, __LINE__); failures++; } \
} while (0)

static void add_bar(menu_t *m, uint32_t bar, const char *label)
{
    CHECK(menu_store(m, menu_w1(MENU_KIND_BAR, bar, 0, 0, 0), menu_label_word(label, 0),
                     menu_label_word(label, 1)) == 0, "store bar");
}

static void add_item(menu_t *m, uint32_t bar, uint32_t item, uint32_t cmd, uint32_t flags,
                     const char *label)
{
    CHECK(menu_store(m, menu_w1(MENU_KIND_ITEM, bar, item, cmd, flags),
                     menu_label_word(label, 0), menu_label_word(label, 1)) == 0, "store item");
}

static void add_sep(menu_t *m, uint32_t bar, uint32_t item)
{
    CHECK(menu_store(m, menu_w1(MENU_KIND_SEP, bar, item, 0, 0), 0, 0) == 0, "store sep");
}

int main(void)
{
    menu_t m;
    uint32_t w1;

    printf("=== test_menu ===\n");

    /* Wire packing round-trips every field, including the top flags. */
    w1 = menu_w1(MENU_KIND_ITEM, 3u, 11u, 0xBEEFu, MENU_F_CHECK | MENU_F_DISABLE);
    CHECK(menu_w1_kind(w1) == MENU_KIND_ITEM, "kind round-trip");
    CHECK(menu_w1_bar(w1) == 3u, "bar round-trip");
    CHECK(menu_w1_item(w1) == 11u, "item round-trip");
    CHECK(menu_w1_cmd(w1) == 0xBEEFu, "cmd round-trip");
    CHECK(menu_w1_flags(w1) == (MENU_F_CHECK | MENU_F_DISABLE), "flags round-trip");
    CHECK(menu_w1(MENU_KIND_MAX, 7u, 31u, 0xFFFFu, MENU_F_MAX) != 0u, "max fields pack");

    /* Eight label bytes per word, NUL padded, and a 16-byte limit. */
    CHECK(menu_label_word("&File", 0) == 0x656C694626ull, "label word 0");
    CHECK(menu_label_word("&File", 1) == 0u, "label word 1 empty");
    CHECK(menu_label_word(0, 0) == 0u, "null label");

    /* Empty model: no titles, nothing hits. */
    menu_init(&m);
    CHECK(m.nbars == 0, "init bars");
    CHECK(menu_bar_hit(&m, 100, 60, 110, 90) == -1, "empty bar hit");
    CHECK(menu_popup_w(&m, 0) == (uint32_t)MENU_POPUP_MIN_W, "empty popup keeps min width");

    /* Notepad-shaped bar: titles first, then items and a separator. */
    add_bar(&m, 0u, "&File");
    add_item(&m, 0u, 0u, 1u, 0u, "&New");
    add_item(&m, 0u, 1u, 2u, 0u, "&Save");
    add_item(&m, 0u, 2u, 0u, MENU_F_DISABLE, "Save &As...");
    add_sep(&m, 0u, 3u);
    add_item(&m, 0u, 4u, 3u, 0u, "E&xit");
    add_bar(&m, 1u, "&Help");
    add_item(&m, 1u, 0u, 9u, MENU_F_CHECK, "&Word Wrap");
    CHECK(m.nbars == 2u, "two bars");
    CHECK(m.bar[0].nitems == 5u && m.bar[1].nitems == 1u, "item counts");
    CHECK(m.bar[0].item[3].kind == (uint8_t)MENU_KIND_SEP, "separator stored");
    CHECK(m.bar[0].item[2].flags == (uint8_t)MENU_F_DISABLE, "disabled flag stored");
    CHECK(m.bar[1].item[0].flags == (uint8_t)MENU_F_CHECK, "checked flag stored");
    CHECK(m.bar[0].item[1].cmd == 2u, "command stored");

    /* Labels truncate at MENU_LABEL-1 bytes and stay terminated. */
    add_item(&m, 1u, 1u, 4u, 0u, "0123456789abcdefghij");
    CHECK(m.bar[1].item[1].label[MENU_LABEL - 1u] == '\0', "label terminated");
    CHECK(m.bar[1].item[1].label[0] == '0' && m.bar[1].item[1].label[14] == 'e',
          "label keeps first 15 bytes");

    /* Out-of-range records are rejected without growing the model. */
    CHECK(menu_store(&m, menu_w1(MENU_KIND_BAR, MENU_BARS, 0, 0, 0), 0, 0) == -1,
          "bar out of range");
    CHECK(menu_store(&m, menu_w1(MENU_KIND_ITEM, 0, MENU_ITEMS, 0, 0), 0, 0) == -1,
          "item out of range");
    CHECK(menu_store(&m, menu_w1(3u, 0, 0, 0, 0), 0, 0) == -1, "unknown kind");

    /* Title columns: first title at the pad, each next after its
     * predecessor. The popup opens under the title, not the window edge. */
    CHECK(menu_title_w(&m, 0) ==
              menu_text_w("&File") + 2u * (uint32_t)CHROME_MENUBAR_TITLE_PAD,
          "title width");
    CHECK(menu_title_x(&m, 0) == (uint32_t)CHROME_MENUBAR_PAD, "first title x");
    CHECK(menu_title_x(&m, 1) ==
              (uint32_t)CHROME_MENUBAR_PAD + menu_title_w(&m, 0),
          "second title x");
    CHECK(menu_title_w(&m, 3) == 0u && menu_title_x(&m, 3) ==
              (uint32_t)CHROME_MENUBAR_PAD + menu_title_w(&m, 0) + menu_title_w(&m, 1) +
                  menu_title_w(&m, 2),
          "unused bars contribute nothing");

    /* Bar hit test: window at (100, 60), band rows 84..103. */
    {
        uint32_t bx = 100u + (uint32_t)CHROME_BORDER + (uint32_t)CHROME_MENUBAR_PAD;
        CHECK(menu_bar_hit(&m, 100, 60, bx, 84) == 0, "band top hit");
        CHECK(menu_bar_hit(&m, 100, 60, bx, 103) == 0, "band last row hit");
        CHECK(menu_bar_hit(&m, 100, 60, bx, 83) == -1, "above the band");
        CHECK(menu_bar_hit(&m, 100, 60, bx, 104) == -1, "below the band");
        CHECK(menu_bar_hit(&m, 100, 60, bx + menu_title_w(&m, 0) - 1u, 90) == 0,
              "last title pixel");
        /* Title boxes touch, as 98's do: the next pixel starts Help. */
        CHECK(menu_bar_hit(&m, 100, 60, bx + menu_title_w(&m, 0), 90) == 1,
              "Help starts where File ends");
        CHECK(menu_bar_hit(&m, 100, 60, bx + menu_title_w(&m, 0) + menu_title_w(&m, 1), 90) == -1,
              "past the last title");
    }

    /* Popup: height counts 20 px rows and 8 px separators plus both
     * borders; width follows the longest label. */
    CHECK(menu_popup_h(&m, 0) == 2u * (uint32_t)MENU_POPUP_BORDER + 4u * (uint32_t)MENU_ITEM_H +
                                     (uint32_t)MENU_SEP_H,
          "popup height");
    CHECK(menu_popup_h(&m, 1) == 2u * (uint32_t)MENU_POPUP_BORDER + 2u * (uint32_t)MENU_ITEM_H,
          "popup height two rows");
    {
        uint32_t want = menu_text_w("Save &As...") + (uint32_t)MENU_POPUP_GUTTER +
                        (uint32_t)MENU_POPUP_PAD_R + 2u * (uint32_t)MENU_POPUP_BORDER;
        if (want < (uint32_t)MENU_POPUP_MIN_W)
            want = (uint32_t)MENU_POPUP_MIN_W;
        CHECK(menu_popup_w(&m, 0) == want, "popup width follows longest label");
    }

    /* Popup box opens under the clicked title and clamps into the frame. */
    {
        menu_box_t b = menu_popup_box(&m, 0, 100, 60);
        CHECK(b.x == 100u + (uint32_t)CHROME_BORDER + menu_title_x(&m, 0), "popup x");
        CHECK(b.y == 60u + (uint32_t)CHROME_H + (uint32_t)CHROME_MENUBAR_H, "popup y");
        CHECK(b.w == menu_popup_w(&m, 0) && b.h == menu_popup_h(&m, 0), "popup size");
        /* A window near the right edge keeps the whole popup visible. */
        b = menu_popup_box(&m, 0, 700, 60);
        CHECK(b.x + b.w <= (uint32_t)GUI_W, "popup clamped right");
        /* A window near the bottom flips the popup above itself. */
        b = menu_popup_box(&m, 0, 60, 480);
        CHECK(b.y + b.h <= (uint32_t)CHROME_WORK_H, "popup clamped below");
        CHECK(b.y < 480u, "popup flips above the title");
    }

    /* Popup hit test walks rows; a separator row is still a row (the
     * caller ignores its command). */
    {
        menu_box_t b = menu_popup_box(&m, 0, 100, 60);
        uint32_t row = b.y + (uint32_t)MENU_POPUP_BORDER;
        CHECK(menu_popup_hit(&m, 0, &b, b.x + 5u, row + 1u) == 0, "row 0");
        CHECK(menu_popup_hit(&m, 0, &b, b.x + 5u, row + (uint32_t)MENU_ITEM_H + 1u) == 1,
              "row 1");
        CHECK(menu_popup_hit(&m, 0, &b, b.x + 5u,
                             row + 3u * (uint32_t)MENU_ITEM_H + 1u) == 3,
              "separator row");
        CHECK(menu_popup_hit(&m, 0, &b, b.x + 5u, b.y + b.h) == -1, "past the popup");
        CHECK(menu_popup_hit(&m, 0, &b, b.x - 1u, row + 1u) == -1, "left of the popup");
    }

    /* Mnemonics: '&' marks the next character and is not matched itself;
     * a mnemonic on a disabled row selects nothing. */
    CHECK(menu_mnemonic_is("&File", 'f'), "mnemonic lower");
    CHECK(menu_mnemonic_is("&File", 'F'), "mnemonic upper");
    CHECK(!menu_mnemonic_is("File", 'f'), "no marker, no mnemonic");
    CHECK(!menu_mnemonic_is("&File", 'i'), "non-mnemonic letter");
    CHECK(menu_bar_mnemonic(&m, 'h') == 1, "bar mnemonic");
    CHECK(menu_bar_mnemonic(&m, 'z') == -1, "absent bar mnemonic");
    CHECK(menu_item_mnemonic(&m, 0, 'n') == 0, "New mnemonic");
    CHECK(menu_item_mnemonic(&m, 0, 's') == 1, "Save mnemonic");
    CHECK(menu_item_mnemonic(&m, 0, 'a') == -1, "disabled Save As mnemonic skipped");
    CHECK(menu_item_mnemonic(&m, 0, 'x') == 4, "Exit mnemonic");

    /* Keyboard order skips separators and disabled rows, and wraps. */
    CHECK(menu_item_first(&m, 0) == 0, "first selectable");
    CHECK(menu_item_next(&m, 0, 0, 1) == 1, "next after New");
    CHECK(menu_item_next(&m, 0, 1, 1) == 4, "disabled + separator skipped");
    CHECK(menu_item_next(&m, 0, 4, 1) == 0, "wraps to the top");
    CHECK(menu_item_next(&m, 0, 0, -1) == 4, "wraps upward");
    CHECK(menu_item_next(&m, 0, -1, 1) == 0, "no focus starts at the top");
    CHECK(menu_item_next(&m, 1, 1, 1) == 0, "single checked row wraps to itself");

    /* All-disabled bar: nothing is selectable. */
    {
        menu_t d;
        menu_init(&d);
        add_bar(&d, 0u, "&Edit");
        add_item(&d, 0u, 0u, 0u, MENU_F_DISABLE, "&Undo");
        add_sep(&d, 0u, 1u);
        CHECK(menu_item_first(&d, 0) == -1, "no selectable rows");
        CHECK(menu_item_next(&d, 0, -1, 1) == -1, "next on empty order");
        CHECK(menu_popup_hit(&d, 0, &(menu_box_t){0, 0, 200, 200}, 5, 5) == 0,
              "disabled row still spans its row");
    }

    if (failures)
    {
        printf("=== test_menu: %d FAILURE(S) ===\n", failures);
        return 1;
    }
    printf("=== test_menu: PASS ===\n");
    return 0;
}
