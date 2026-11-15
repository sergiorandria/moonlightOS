# Desktop application contract

This is the layer above a microkernel: one display server owns the scanout
framebuffer, a window manager owns geometry and focus, a shell owns desktop
policy, and applications own their client pixels. The contract below is what
keeps those statements true under feature pressure.

## 1. Window model

A window is identified by a stable id, not by its position in a paint list.

```
outer rect = { x, y, w, h }          // what the manager composes and hit-tests
client rect = outer inset by chrome  // what the app may paint
```

The manager owns:

- z-order and activation;
- occlusion and damage;
- minimize/restore, drag clamping to the work area;
- non-client hit-testing (caption, border, close, minimize);
- focus and input routing.

The manager does **not** paint. Keep it a pure module (`wm.h` + `compositor.c`)
so it can be host-tested without a framebuffer.

When a list or strip displays open windows, distinguish **index** from **id**:

```
ids = [2, 5, 7]          // open ids, stable order
press index 1 -> id 5    // explicit mapping
```

If a closed window collapses the list and the code treats the press index as
the id, every later button opens or raises the wrong window. This bug is easy
to write and hard to see in a screenshot.

### Fixed slots vs dynamic windows

A fixed slot table (`WM_N` surfaces, one per app) is a valid small-system
choice. Its price is explicit:

- a window cannot resize beyond its surface, so there is no maximize;
- every app must be assigned a slot;
- surfaces are a fixed arena, not per-window allocations.

Pay that price only if it is documented. Adding resize later requires, in order:

1. a surface allocator or a DC/region model;
2. `WM_SIZE` handling in every app (layout, not just a bigger paint area);
3. manager support for non-client recalculation;
4. tests for minimum size and restored geometry.

Do not advertise maximize before all four exist.

## 2. Chrome geometry: one source of truth

Put the palette, border width, caption height, close/minimize rectangles,
taskbar bands, menu rows, tray and work area in one header. Paint and hit-test
call the same functions:

```
chrome_close_rect(x, y, w)   // used by the painter and the input router
chrome_menu_row_y(i)         // used by the highlighter and the click handler
```

A duplicated rectangle always drifts. A duplicated palette produces
"almost Win98" colours that are individually plausible and collectively wrong.

Geometry rules that survive rewrites:

- Buttons are the same rectangle in raised, pressed, focused and disabled
  states; only the bevel/palette changes.
- The caption's active/inactive colours are a state lookup, not two painters.
- Taskbar button widths are a function of the open-window count, the strip's
  fixed edges, a minimum, and a maximum. Compute, do not hard-code N rectangles.
- The work area stops above the taskbar; dragging clamps there.

## 3. Child controls

A control is data, not a function with hidden state:

```
class: BUTTON | CHECK | RADIO | STATIC | EDIT
id:    caller-chosen, reported on activation (the WM_COMMAND shape)
rect:  client coordinates
label: borrowed pointer, owned by the caller
flags: focus, down, checked, disabled
```

The list owns:

- **hit testing** in reverse paint order (the topmost control wins);
- **Tab order** forward and backward, skipping statics and disabled controls;
- **press state** and activation: a push button reports its id; a check toggles;
  a radio clears its peers;
- **labels** are not copied, so the caller must keep the bytes alive.

Why this shape: in Windows 98, common controls are USER window classes. REA
shows `comctl32.dll` importing `USER32!RegisterClassA`,
`USER32!CreateWindowExA` and `USER32!DefWindowProcA`; a list view is the
registered class `SysListView32`, a status bar is `msctls_statusbar32`. The
control library sits above the window manager and shares its child hierarchy.
A widget toolkit with its own window tree or event loop is an architectural
regression.

### The lifetime trap

A caption helper often returns a shared static buffer:

```
const char *key_label(int k) { static char b[2]; ... return b; }
```

If each control stores that pointer, every digit control ends up showing the
last digit formatted. Copy into caller-owned storage (a label pool) before
adding the control. The same trap exists in any language when a caption is a
borrowed pointer into a buffer that a later call overwrites: copy at the
boundary, or make the model own the bytes.

### The keyboard contract

- Tab / Shift+Tab move focus; the ring wraps.
- Space presses the focused button; Enter is a dialog default, which may differ
  from "press the focused control".
- A focus ring must be painted from the same record the hit-test uses, or it
  will eventually frame a different rectangle.
- Disabled controls are skipped by the keyboard. This reference model also
  makes them pointer-transparent; Win98 lets a disabled control consume the
  click and beep. Pick one and state it, because the difference is visible.

## 4. Shell policy

The shell is a client. Its desktop icons, taskbar, Start menu and file views are
policy models:

- one action table maps row/index to behaviour; paint, hover, hit-test and
  activation read it;
- a menu row that draws an app icon must behave like an app row;
- a taskbar button is one per open window, with an explicit index-to-id map;
- the active window's button minimizes, a minimized window's restores, any
  other raises (the familiar taskbar policy);
- the shell never issues power instructions or device I/O directly.

Modal UI (Run dialog, message box) must take the keyboard while it is open and
must not leak the press that dismissed it to the window underneath.

## 5. Painting and damage

- **One LFB writer.** The display server. Apps paint into their own surface;
  the compositor copies.
- **Double buffer.** Compose into the back frame, then flip once. Painting into
  the scanned-out buffer guarantees tearing.
- **Pointer in frame.** A save-under sprite restored after a flip can restore
  pixels from the wrong frame. Paint the pointer as the last layer.
- **Damage.** Track dirty bands and compose only when something changed. A
  console line under a window must not force a full-window repaint.
- **Occlusion.** If you compute visible area, test the union of higher windows
  against the window's rectangle; include the case of no occluders and full
  occlusion.
- **Fail closed.** If the display did not bind, print the failure marker and
  stop. Never write pixels through an unmapped BAR.

## 6. Input

- One reader owns the keyboard/mouse transport, translates raw codes, updates
  modifier state, and routes by region.
- Routing order: global shortcuts, taskbar, open panel/modal, window under the
  pointer, client.
- Alt+Tab / Alt+F4 (or the platform's equivalents) are consumed by the desktop;
  the console must not receive modifier garbage.
- A text field needs cursor position, insertion, backspace/delete, and a
  bounded buffer. Pasting is a clipboard service, not a loop of key events.
- Mouse routing distinguishes press, drag and release; a drag that leaves the
  window still belongs to the window until release.

## 7. Application recipe

For a new app:

1. **State model** in a pure header: no pixels, no globals, no allocation.
   Include the rules and the win/lose/reset transitions.
2. **Client size** as constants, asserted against the window cap and work area.
3. **Paint** reads the model and the shared geometry; it decides nothing.
4. **Input** maps keys/points to model operations and marks the frame dirty.
5. **Host tests** for rules, boundaries, and reset.
6. **QEMU probe** that opens the app from the real shell, drives real input,
   and asserts the visible result (not just that a window exists).

Two apps that share a grid or board should share the geometry helpers, not copy
the numbers.

## 8. Windows 98 case study (measured with REA)

The shipped Windows 98 SE image (ISO, `win98/*.CAB`, 6,427 files) is useful as a
reference because it exposes the seams of a mature GUI stack:

| Module | Evidence | Lesson |
|---|---|---|
| `user.exe` / `gdi.exe` (NE, 16-bit) | rejected by the analyser | the real window manager and rasteriser are the resident modules |
| `user32.dll` (648 exports) | 93 KERNEL32 thunk helpers, no `CreateWindow*` | Win32 USER is a surface over 16-bit USER |
| `gdi32.dll` (339 exports) | 109 KERNEL32 thunks, full DC/object model | GDI is a drawing model, not a framebuffer API |
| `comctl32.dll` (179 exports) | imports `USER32!RegisterClassA`, `CreateWindowExA`, `DefWindowProcA` | controls are USER window classes |
| `comdlg32.dll` (24 exports) | USER32 + COMCTL32 + SHELL32 + SHLWAPI imports | dialogs are compositions |
| `shell32.dll` (365 exports) | `DllGetClassObject`, shell classes | the shell namespace is a COM service |
| `explorer.exe` (0 exports) | 145 USER32 imports, 0 exports | the shell is a client process, not kernel/USER internals |
| `shlwapi.dll` (710 exports) | 185 KERNEL32, 202 USER32 imports | path/string policy is a library |

Class-name strings confirm the same picture: `SysListView32`,
`SysTabControl32`, `msctls_statusbar32`, `CabinetWClass`, `Progman`,
`Shell_TrayWnd`.

The portable rules distilled from it:

1. One window manager, many clients (including the shell).
2. Controls are child windows and notify by id.
3. Dialogs compose existing pieces; do not create a subsystem per dialog.
4. Shell state is policy (registry in Win98, a compiled model in a small OS).
5. GDI-style damage/clip is a model; per-window offscreen surfaces are a
   different, valid choice with different costs.
6. Non-client geometry belongs to the manager.

Deliberate deviations to document if you make them:

- one 64-bit userspace instead of a 16/32-bit thunk split;
- fixed client surfaces instead of DCs (no resize until `WM_SIZE` layouts);
- compiled-in shell model instead of a registry;
- a small shell namespace instead of COM.

## 9. Review smells

- paint and hit-test compute different rectangles;
- an app writes the LFB or another window's surface;
- a taskbar/menu press maps an index to a slot without an id table;
- a control stores a transient caption pointer;
- resize/maximize exists without `WM_SIZE` layout;
- a pointer is restored from a save-under buffer after a frame flip;
- the shell issues a device/power operation directly;
- a window manager function paints pixels;
- geometry constants appear in two files;
- a probe only checks that a window opened, not that the interaction worked.
