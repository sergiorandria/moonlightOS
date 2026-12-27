/* userspace/gui/compositor.c - Window layout + occlusion math. No LFB touch:
 * the gui ELF (tid 10) is the only compositor that may paint.
 *
 * Each window keeps its rectangle, z-order, title and minimized flag, so
 * wm_compose() can report how many windows actually contribute visible
 * pixels. A window is fully occluded when the union of the higher windows'
 * intersections covers its area; that union is computed exactly by
 * inclusion-exclusion (at most WM_N-1 occluders, so at most eight subsets).
 * Pure C99, no allocation.
 */
#include "compositor.h"

#include "comp_state.h"
#include "comp_occlusion.h"
#include "comp_lifecycle.h"
#include "comp_focus.h"
#include "comp_destroy.h"
#include "comp_mutate.h"
#include "comp_minimize.h"
#include "comp_maximize.h"
#include "comp_query.h"
#include "comp_order.h"
