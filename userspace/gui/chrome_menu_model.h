/*
 * chrome_menu_model.h - Start menu row actions and app-row classification.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_MENU_MODEL_H
#define GUI_CHROME_MENU_MODEL_H

/* Start-menu row -> action. Paint, hit-test and the click handler all read
 * this one table, so a row can never be labelled "Restart" and do something
 * else. */
static inline uint32_t chrome_menu_action(uint32_t i)
{
    switch (i)
    {
    case 0u:
        return CHROME_MENU_ACT_COMPUTER;
    case 1u:
        return CHROME_MENU_ACT_BROWSER;
    case 2u:
        return CHROME_MENU_ACT_EDITOR;
    case 3u:
        return CHROME_MENU_ACT_CALC;
    case 4u:
        return CHROME_MENU_ACT_MINES;
    case 5u:
        return CHROME_MENU_ACT_PAINT;
    case 6u:
        return CHROME_MENU_ACT_SOL;
    case 7u:
        return CHROME_MENU_ACT_CHARMAP;
    case 8u:
        return CHROME_MENU_ACT_TRASH;
    case 9u:
        return CHROME_MENU_ACT_RUN;
    case 10u:
        return CHROME_MENU_ACT_RESTART;
    case 11u:
        return CHROME_MENU_ACT_OFF;
    default:
        return 0u;
    }
}

/* 1 for the menu rows that open a window (icon box + label), 0 for the
 * Run row and the machine-lifecycle rows. Paint and hit-test read this, so a
 * row cannot be drawn as an app entry and behave like a power button. */
static inline int chrome_menu_is_app(uint32_t i)
{
    uint32_t a = chrome_menu_action(i);
    return a == CHROME_MENU_ACT_COMPUTER || a == CHROME_MENU_ACT_BROWSER ||
           a == CHROME_MENU_ACT_TRASH || a == CHROME_MENU_ACT_EDITOR ||
           a == CHROME_MENU_ACT_CALC || a == CHROME_MENU_ACT_MINES ||
           a == CHROME_MENU_ACT_PAINT || a == CHROME_MENU_ACT_SOL ||
           a == CHROME_MENU_ACT_CHARMAP;
}

#endif /* GUI_CHROME_MENU_MODEL_H */
