/*
 * mines_face.h - smiley face painting.
 *
 * Verbatim split from mines/main.c; included only by main.c in
 * the mines single-TU build. Not standalone: shares app, game and
 * letterbox state defined in earlier unity headers.
 */
#ifndef MINES_FACE_H
#define MINES_FACE_H

/* The smiley: raised button, yellow face, X eyes on a loss, and the whole
 * face shifts one pixel while the pointer holds it down. */
static void paint_face(void)
{
    uint32_t x = MS_FACE_X + ms_ox, y = MS_FACE_Y + ms_oy;
    uint32_t ox = face_down ? 1u : 0u;
    uint32_t ink = WIN98_DARK;

    app_fill(&app, x, y, MS_FACE_W, MS_FACE_H, WIN98_FACE);
    app_bevel(&app, x, y, MS_FACE_W, MS_FACE_H, face_down ? 0 : 1);
    app_fill(&app, x + 4u + ox, y + 4u + ox, 12u, 12u, 0xFFFF00u);
    app_fill(&app, x + 5u + ox, y + 3u + ox, 10u, 14u, 0xFFFF00u);
    if (game.face == MS_FACE_LOSE)
    {
        app_fill(&app, x + 7u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 8u + ox, y + 8u + ox, 1u, 1u, ink);
        app_fill(&app, x + 9u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 12u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 13u + ox, y + 8u + ox, 1u, 1u, ink);
        app_fill(&app, x + 14u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 9u + ox, y + 13u + ox, 6u, 1u, ink); /* frown */
        app_fill(&app, x + 8u + ox, y + 12u + ox, 1u, 1u, ink);
        app_fill(&app, x + 15u + ox, y + 12u + ox, 1u, 1u, ink);
        return;
    }
    app_fill(&app, x + 8u + ox, y + 7u + ox, 1u, 2u, ink);
    app_fill(&app, x + 13u + ox, y + 7u + ox, 1u, 2u, ink);
    if (game.face == MS_FACE_WIN)
    {
        app_fill(&app, x + 9u + ox, y + 12u + ox, 6u, 1u, ink); /* grin */
        app_fill(&app, x + 8u + ox, y + 11u + ox, 1u, 1u, ink);
        app_fill(&app, x + 15u + ox, y + 11u + ox, 1u, 1u, ink);
    }
    else
    {
        app_fill(&app, x + 9u + ox, y + 14u + ox, 4u, 1u, ink); /* smile */
        app_fill(&app, x + 8u + ox, y + 13u + ox, 1u, 1u, ink);
        app_fill(&app, x + 13u + ox, y + 13u + ox, 1u, 1u, ink);
    }
}

#endif /* MINES_FACE_H */
