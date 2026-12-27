/* userspace/gui/solitaire.h - Klondike Solitaire, the 98 pack (window id 6).
 *
 * The 98 deal without the drag: one card at a time, click the source then
 * the destination, which is the whole interaction this desktop has (a press
 * either picks up a window or acts inside one; there is no free-floating
 * drag of a client-owned card). Everything else is the real game - a
 * seven-column tableau, four foundations, a stock that deals one card to
 * the waste and takes its whole waste back when it runs out, alternate
 * colour descending on the tableau, Ace-to-King by suit on the
 * foundations, and hidden cards that flip as soon as a move exposes them.
 *
 * HIDDEN INFORMATION. The stock is the only pile with face-down cards, and
 * its order is exactly the shuffled remainder of the deck, so the model
 * keeps the whole deck in plain arrays with an `up` flag per card: the
 * painter reads the flag, and there is no second representation that could
 * disagree with it.
 *
 * The pile arrays are fixed 52-entry arrays per pile. That is 52 * 5 bytes
 * over 13 piles, ~3.5 KB, which the gui image has; it also means no
 * allocation and no pointer graph, so tests can copy a game by value and
 * check each rule directly.
 *
 * Portable C99, stdint.h only. No allocation, no float, no host calls.
 */
#ifndef GUI_SOLITAIRE_H
#define GUI_SOLITAIRE_H

#include <stdint.h>

#include "sol_geometry.h"
#include "sol_art.h"
#include "sol_cards.h"
#include "sol_rules.h"
#include "sol_deal.h"
#include "sol_moves.h"
#include "sol_draw.h"
#include "sol_hit.h"
#include "sol_click.h"
#include "sol_auto.h"

#endif /* GUI_SOLITAIRE_H */
