/*
 * sol_geometry.h - client and card geometry constants.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_GEOMETRY_H
#define GUI_SOL_GEOMETRY_H

/* ---- geometry (client pixels, 400x300) --------------------------------- */
#define SOL_CLIENT_W 400u
#define SOL_CLIENT_H 300u

#define SOL_CARD_W 32u
#define SOL_CARD_H 44u
#define SOL_GAP 3u
#define SOL_DX (SOL_CARD_W + SOL_GAP) /* 35 */

#define SOL_TAB_N 7
#define SOL_FOUND_N 4

#define SOL_TOP_Y 3u
#define SOL_TAB_Y 52u
#define SOL_TAB_X0 4u
#define SOL_STOCK_X 4u
#define SOL_WASTE_X (SOL_STOCK_X + SOL_DX) /* 39 */
#define SOL_FOUND_X0 256u
#define SOL_FOUND_Y 3u

/* Cascade step for tableau cards. A long column compresses the step so the
 * last card still lands inside the client area: SOL_TAB_SPAN is the room
 * below the first card. */
#define SOL_TAB_STEP 14u
#define SOL_TAB_SPAN (SOL_CLIENT_H - SOL_TAB_Y - SOL_CARD_H) /* 204 */


#endif /* GUI_SOL_GEOMETRY_H */
