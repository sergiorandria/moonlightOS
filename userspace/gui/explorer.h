/* userspace/gui/explorer.h - File System + Trash: model, geometry and colour.
 *
 * File System and Trash are one application (apps/files): one compartment
 * that owns two windows. They share the delete bits - a file deleted in one
 * window is the entry the other lists - so splitting them into two
 * compartments would need a files service between them for no user-visible
 * gain. The client ABI's APP_WINS is two for exactly this app.
 *
 * The model here is deliberately tiny and pure so the interesting behaviour -
 * which entries a folder shows, what a delete does, what a restore re-shows -
 * is host-testable without a framebuffer (tests/test_explorer.c). The paint
 * helpers at the bottom (type column, row icon) are shared by the app and by
 * the display server's hosted fallback for an image without build/files.elf,
 * so an entry cannot look like one thing in the app and another in the
 * fallback.
 *
 * The tree is the Linux one, not a Windows drive letter: `/` is the root and
 * its children are the directories a Linux user actually looks at. It is
 * still a fixed table - this kernel has an initrd and a vault, not a general
 * VFS - so the display is a faithful *view* of a small namespace rather than
 * a drive enumeration that does not exist. Deletion marks a node; Trash
 * lists the marked nodes; restore clears the mark. Nothing is copied, so a
 * restored folder brings its children back with it.
 *
 * Portable C99, stdint.h only, no allocation, no host calls.
 */
#ifndef GUI_EXPLORER_H
#define GUI_EXPLORER_H

#include <stdint.h>

#include "icons.h"


#include "ex_nodes.h"
#include "ex_state.h"
#include "ex_keyboard.h"
#include "ex_trash.h"
#include "ex_geometry.h"
#include "ex_roles.h"
#include "ex_render.h"

#endif /* GUI_EXPLORER_H */
