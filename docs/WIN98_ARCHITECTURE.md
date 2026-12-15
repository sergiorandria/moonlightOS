# Windows 98 SE as the GUI reference model

This document records what the shipped Windows 98 Second Edition image
actually contains, measured with REA, and how MoonlightOS maps that
architecture onto its own display server. It is a design reference, not a
compatibility claim: nothing here says MoonlightOS runs Win32 binaries.

The source artifact is `/home/sergio/Downloads/Windows 98 Second Edition.iso`
(ISO 9660, `WIN98 SE`, 1999-04-23). The ISO's `win98/*.CAB` volumes were
unpacked with `7z` (6,427 files, 328,591,864 bytes), and the PE images below
were opened with REA (exports, imports and the class-name string tables).

## 1. The layered stack the image ships

The 32-bit DLLs are **not** the window manager. They are the Win32 API
surface over the 16-bit `USER`/`GDI` resident modules, which is why their
import tables are dominated by 16→32 thunk helpers:

| Module | Format | Role observed |
|---|---|---|
| `krnl386.exe` | NE (16-bit) | KERNEL resident: memory, modules, DOS/BIOS glue |
| `user.exe` | NE (16-bit) | USER resident: window manager, classes, message queue, input, menus, clipboard |
| `gdi.exe` | NE (16-bit) | GDI resident: DCs, GDI objects, rasteriser, bitmaps |
| `user32.dll` | PE32 | Win32 USER API over `user.exe` |
| `gdi32.dll` | PE32 | Win32 GDI API over `gdi.exe` |
| `comctl32.dll` | PE32 | Common controls, built **on** USER/GDI |
| `comdlg32.dll` | PE32 | Common dialogs, built on USER/COMCTL/SHELL |
| `shell32.dll` | PE32 | Shell namespace + shell windows |
| `explorer.exe` | PE32 GUI | The shell process: a pure USER32 client |
| `shlwapi.dll` | PE32 | Path/string/registry/stream utility library |
| `shdocvw.dll` | PE32 | Shell view / browser control, favorites, URLs |

REA rejects `user.exe`, `gdi.exe` and `krnl386.exe` with
`unsupported NE executable in MZ image`, so the 16-bit internals are not
disassembled here. The PE layer is enough to establish the architecture: it
shows what the Win32 surface is made of and which module owns which job.

| File | SHA-256 |
|---|---|
| `user.exe` | `fe4bedde380982f81e12d73de6a87d65fb21e9dba76f714c74bbd4d4e8bfad53` |
| `gdi.exe` | `cc6c5c227108e7ace5ce72b42f810f718ce8c2413acda9edfe5a6c946678a16f` |
| `krnl386.exe` | `fd48ebe1cc8c6558ab26c1c0e7b5492aa8f3a0dc54a2da801ec82ef093a662e7` |
| `user32.dll` | `cf868d4cb683e68e8797ec53b2d9a5c7047d022301f9e71631b0d69e71c314a7` |
| `gdi32.dll` | `8d19211138ad53f473bd276832af1d75289f074a2428f5f814c2ae53fe0bbe21` |
| `comctl32.dll` | `2b2f3147fd6c95d939b01b50390732a359866322c4feaaeeccaa8c70c12f8aae` |
| `comdlg32.dll` | `aa6bdfbd7d86814001f318be0d7d952fd4df4575c319a09b7d6c9a7c6d7a7c83` |
| `shell32.dll` | `533c5809a9b6bdb236cce17a14c03ff251c4ca4d00790ea8e8034ee5d14d7f61` |
| `explorer.exe` | `3884c936c6973cf97c00d4f09d69ef4af98278a545ce061e42d5d417d0f632d5` |
| `shlwapi.dll` | `731b1ffdcb821a87e8ef1aa92fc956a0c385eaa6b8f4ad20c89db8b923f1aeae` |
| `shdocvw.dll` | `128c0df32fb5e688597ed7233cd9f883cebaf766ea643a7e01c15b393df3a687` |

## 2. Measured evidence

### 2.1 `user32.dll` — the Win32 USER surface (648 exports)

The export names are the canonical USER object model:

- **Window classes and creation** — `CreateWindowExA/W`, `RegisterClass`
  (through `GetClassInfo`/`GetClassName` in clients), `DefWindowProcA/W`,
  `CallWindowProcA/W`, `AdjustWindowRectEx`.
- **Message loop** — `GetMessageA/W`, `PeekMessageA/W`, `DispatchMessageA/W`,
  `PostMessageA/W`, `SendMessageA/W` (+ `SendMessageTimeout`,
  `SendMessageCallback`, `PostThreadMessage`, `WaitMessage`,
  `ReplyMessage`, `InSendMessage`).
- **Painting / non-client** — `BeginPaint`, `EndPaint`, `GetDCEx`,
  `GetWindowDC`, `InvalidateRect`, `ValidateRect`, `UpdateWindow`,
  `SetWindowPos`, `GetClientRect`, `GetWindowRect`, `MapWindowPoints`,
  `ScreenToClient`, `ClientToScreen`.
- **Child windows** — `GetParent`, `SetParent`, `GetWindow`, `GetTopWindow`,
  `ChildWindowFromPoint`, `SetWindowLongA/W` (`GWLP_WNDPROC`,
  `GWLP_USERDATA`, `GWLP_ID`), `EnableWindow`, `IsWindowEnabled`.
- **Dialogs** — `DialogBoxParamA/W`, `DialogBoxIndirectParam`,
  `CreateDialogParam`, `EndDialog`, `GetDlgItem`, `SetDlgItemText`,
  `CheckDlgButton`, `CheckRadioButton`, `IsDlgButtonChecked`,
  `GetNextDlgTabItem`, `MapDialogRect`.
- **Menus** — `CreateMenu`, `CreatePopupMenu`, `AppendMenuA/W`,
  `TrackPopupMenu`, `SetMenu`, `GetSystemMenu`, `EnableMenuItem`,
  `CheckMenuItem`, `SetMenuDefaultItem`.
- **Input** — `GetMessagePos`, `GetCursorPos`, `SetCapture`,
  `ReleaseCapture`, `GetCapture`, `SetFocus`, `GetFocus`, `SetTimer`,
  `KillTimer`, `RegisterHotKey`, `GetKeyState`, `GetAsyncKeyState`.
- **Clipboard** — `OpenClipboard`, `CloseClipboard`, `EmptyClipboard`,
  `GetClipboardData`, `SetClipboardData`, `EnumClipboardFormats`,
  `CountClipboardFormats`, `ChangeClipboardChain`, `SetClipboardViewer`.
- **Desktop objects** — `CreateWindowStation`, `CreateDesktop`,
  `SwitchDesktop`, `CloseDesktop`, `GetThreadDesktop`.
- **MDI, hooks, carets, accelerators, DDE** — `CreateMDIWindow`,
  `SetWindowsHookEx`, `CallNextHookEx`, `CreateCaret`, `ShowCaret`,
  `CreateAcceleratorTable`, `TranslateAccelerator`, the `Dde*` family.

Its imports are the proof of the thunk layer: 93 `KERNEL32` thunk helpers
(`FT_Thunk`, `FT_Exit*`, `SMapLS*`, `MapSL`, `MapHInstLS_PN`), 5
`GDI32` metafile/charset calls, and 4 `ADVAPI32` registry calls. There is
no `GDI32` drawing import and no `KERNEL32!CreateWindow*`: `user32.dll`
forwards the window manager to 16-bit `USER`.

### 2.2 `gdi32.dll` — the Win32 GDI surface (339 exports)

The same thunk shape (109 `KERNEL32` thunk imports, 5 registry calls) over
a complete graphics object model:

- **DC lifecycle** — `CreateDCA/W`, `CreateCompatibleDC`, `DeleteDC`,
  `SaveDC`, `RestoreDC`, `GetDC`/`ReleaseDC` are USER's; GDI owns the
  drawing context contents.
- **Objects** — `CreatePen`, `CreateSolidBrush`, `CreateFontIndirect`,
  `CreatePalette`, `CreateBitmap`, `CreateDIBSection`, `SelectObject`,
  `DeleteObject`, `GetObject`.
- **Raster** — `BitBlt`, `StretchBlt`, `PatBlt`, `SetPixelV`, `GetPixel`,
  `StretchDIBits`, `SetDIBitsToDevice`.
- **Regions and clipping** — `CreateRectRgn`, `CreateEllipticRgn`,
  `CombineRgn`, `SelectClipRgn`, `ExtSelectClipRgn`, `IntersectClipRect`,
  `ExcludeClipRect`, `GetClipBox`, `PtInRegion`.
- **Paths and shapes** — `BeginPath`, `EndPath`, `FillPath`, `StrokePath`,
  `Polygon`, `Polyline`, `Ellipse`, `RoundRect`, `Arc`, `Chord`, `Pie`.
- **Text** — `TextOutA/W`, `ExtTextOutA/W`, `DrawTextA/W` (USER),
  `GetTextExtentPoint32`, `GetTextMetrics`, `EnumFontFamiliesEx`.
- **Coordinate spaces** — `SetMapMode`, `SetWindowExtEx`,
  `SetViewportExtEx`, `SetWindowOrgEx`, `LPtoDP`, `DPtoLP`,
  `SetWorldTransform` (through the NT-style extensions).
- **Metafiles** — `CreateMetaFile`, `PlayMetaFile`, `CreateEnhMetaFile`.

### 2.3 `comctl32.dll` — controls are USER window classes (179 exports)

This is the most important architectural lesson. `comctl32.dll` exports
**entry points and helpers, not control procedures**: `InitCommonControlsEx`,
`CreateToolbarEx`, `CreateStatusWindowA/W`, `CreateUpDownControl`,
`CreatePropertySheetPage`, `PropertySheetA/W`, `ImageList_*`, `FlatSB_*`,
`MakeDragList`, `_TrackMouseEvent`, `DrawStatusTextA`, `MenuHelp`.

Its import table shows what it does with them:

- `USER32.dll` (170 imports) including `RegisterClassA`,
  `CreateWindowExA`, `DefWindowProcA`, `SetWindowLongA`, `SendMessageA`,
  `BeginPaint`, `EndPaint`, `GetDC`, `InvalidateRect`, `SetWindowPos`.
- `GDI32.dll` (83 imports): `CreateDIBSection`, `StretchDIBits`,
  `SelectPalette`, `CreateSolidBrush`, regions and text metrics.
- `KERNEL32.dll` (95 imports): critical sections, threads, resources.

So a list view is the registered class `SysListView32`, a tree view is
`SysTreeView32`, a status bar is `msctls_statusbar32`, and a tab control
is `SysTabControl32`; `InitCommonControlsEx` registers the classes and the
client creates them with `CreateWindowEx`. The shell's own binaries carry
those class names: `shell32.dll` contains `SysListView32`, `SysAnimate32`,
`CabinetWClass`, `Progman`, `Shell_TrayWnd`; `explorer.exe` contains
`SysTabControl32`, `CabinetWClass`, `ExploreWClass`, `Shell_TrayWnd`.

Consequences for a clone: the control library must sit **above** the
window manager, share its window/child hierarchy, receive its messages,
and paint through GDI. A widget toolkit with its own event loop or its own
tree would be an architectural regression.

### 2.4 `comdlg32.dll` — dialogs are compositions, not new subsystems (24 exports)

`ChooseColor`, `ChooseFont`, `FindText`, `ReplaceText`, `GetOpenFileName`,
`GetSaveFileName`, `PrintDlg`, `PageSetupDlg`, `CommDlgExtendedError`.
These are ordinary dialogs built from existing pieces: the imports are
USER32 (104; `DialogBoxIndirectParamA`, `CreateDialogIndirectParamA`,
`GetDlgItem`, `SetWindowLongA`, `BeginPaint`), COMCTL32 (9; toolbar and
image-list), SHELL32 (35; `SHGetFileInfoA`, `SHGetSpecialFolderPathA`,
`SHGetPathFromIDListA`, `SHAddToRecentDocs`) and SHLWAPI (12; path
manipulation). The file dialog is shell policy, not a kernel feature.

### 2.5 `shell32.dll` — a COM namespace plus shell windows (365 exports)

Most exports are ordinals; the named ones include
`CommandLineToArgvW`, `Control_RunDLL`, `SHExitWindowsEx`,
`DllGetClassObject`, `DllGetVersion`. `DllGetClassObject` is the visible
sign of the COM-based shell namespace (desktop folder, shell folders,
extensions), and the import table shows USER32 window classes,
GDI32 drawing, SHLWAPI helpers and COMCTL32 views. The string table adds
the window classes the shell registers (`Progman`, `Shell_TrayWnd`,
`CabinetWClass`, `FakeDesktopWClass`) and the registry paths behind
desktop/taskbar policy.

### 2.6 `explorer.exe` — the shell is a client process (0 exports)

`explorer.exe` exports nothing and imports USER32 145 times
(`CreateWindowExA`, `DefWindowProcA`, `SetWindowLongA`, `PostMessageA`,
`GetMessage*`, `GetSystemMetrics`, `SetTimer`, `GetMenuState`,
`EnableMenuItem`), KERNEL32 63, GDI32 14, COMCTL32 26, SHLWAPI 17 and
ADVAPI32 9 (`RegEnumValueA`, `RegQueryInfoKeyA`, `GetUserNameA`).

This settles the layering: the desktop, taskbar and Start menu are not
kernel or USER internals. They are one more USER32 client that registers
its window classes and draws with GDI, exactly like any application.
Taskbar state is registry-backed policy.

### 2.7 `shlwapi.dll` and `shdocvw.dll` — utility and view layers

`shlwapi.dll` has 710 exports, almost all path/string/registry/stream
policy: `PathCombine`, `PathCanonicalize`, `PathFindFileName`,
`PathMatchSpec`, `PathRelativePathTo`, `StrCmpNIA`, `StrTrimA`,
`SHGetValueA`, `SHCreateStreamOnFileA`, `AssocQueryStringA`,
`ColorHLSToRGB`. It imports KERNEL32 185, USER32 202, GDI32 46, ADVAPI32
33: a library, not a service.

`shdocvw.dll` (117 exports) is the shell view/browser: `DllGetClassObject`,
`DllRegisterWindowClasses`, favorites (`AddUrlToFavorites`,
`DoOrganizeFavDlg`), URL handling (`URLQualify`, `OpenURL`), and the
`IWebBrowser`-style embedding surface. Its imports are dominated by
SHLWAPI (344), USER32 (112) and COMCTL32 (46) with SHELL32 (52).

### 2.8 Dialog templates — the numbers the chrome is made of

`comdlg32.dll` ships 12 `RT_DIALOG` templates and `shell32.dll` 56; every
one is laid out in dialog units against the same `MS Shell Dlg` 8 pt
font, and the same handful of numbers repeats. At 96 dpi a horizontal
dialog unit is 1.5 px and a vertical one about 1.6 px, so these are the
values that decide what a 98 dialog looks like:

| Measurement | Shipped value | Where observed |
|---|---|---|
| Template font | `MS Shell Dlg`, 8 pt | every template in both DLLs |
| OK/Cancel button | 50 × 14 DU (75 × 23 px) | Open 1536, Find 1540, Replace 1541, **Run shell32:1003** |
| Compact button | 44–48 × 14 DU | Color 3400 (44), Print 1538 (48) |
| Vertical button pitch | 18 DU = 14 + 4 | Open 1536: y = 6, 24, 46, 68 |
| Horizontal button pitch | 52–54 DU = 50 + 4 | Print 1538: x = 180, 232; Run 1003: 62, 116, 170 |
| Button to frame | 6–8 DU (9–12 px) | Open 1536 right 268−262 = 6; Run 1003 = 7 |
| Group-box inset | 8 DU, first row 16 DU down | Print 1538: box 8,4 272×84, content x = 16, y = 20 |
| Column gutter | 14 DU | Open 1536: column 1 ends 96, column 2 starts 110 |
| Static label | 8–9 DU high | every label |
| Edit field | 12 DU high | Open 1536 file-name field |
| Dialog padding | 6 DU | Open 1536: first control at 6,6 |

The Run box in `gui/chrome.h` takes the 50 × 14 button, the 6 DU margin
and the 4 DU gap from those templates. Its width, 340 px, is the shipped
`Run` dialog's 227 DU (≈340 px); its height stays 128 px because this
font advances 8 px and the box carries no 32 × 32 banner icon, so copying
the template's 85 DU would leave empty space instead of adding hierarchy.

## 3. The architecture distilled

1. **One window manager, many clients.** USER owns the class registry,
   the message queue, the window tree (parent/child), input capture,
   focus, non-client hit-testing, menus and dialogs. Every visible thing
   above the desktop, including the shell and the taskbar, is a client.
2. **Controls are child windows.** `comctl32` proves it: it registers
   classes and creates windows through USER, paints through GDI, and the
   parent receives `WM_COMMAND` by control id.
3. **Dialogs are compositions.** A common dialog is a dialog template, a
   few child controls, shell data sources and path helpers.
4. **The shell is policy, not mechanism.** `explorer.exe` is a USER32
   client; its state (which folder, which taskbar buttons) lives in the
   registry, not in the window manager.
5. **GDI is a drawing model, not a framebuffer API.** DCs, selected
   objects, regions and clip boxes are how a window paints only its
   damage; there is no per-window offscreen surface in the contract.
6. **Non-client geometry is the manager's.** `AdjustWindowRectEx`,
   `BeginPaint`'s clip box, `WM_NCCALCSIZE`/`WM_NCHITTEST` keep caption,
   border and client consistent in one place.

## 4. Mapping onto MoonlightOS today

MoonlightOS is a microkernel with a userspace display server (`gui.elf`,
tid 10) that owns the LFB, the compositor arena and all chrome. The
Windows 98 stack maps like this:

| Win98 concept | MoonlightOS equivalent | Status |
|---|---|---|
| USER window manager | `userspace/gui/compositor.c` + `wm.h` (id-keyed windows, z-order, focus, minimize, drag, occlusion) | built, single-process |
| Window class registry | `chrome_win.h` descriptors for chrome-owned modals (Run box, message box) dispatched by `gui_hw.c`; no public class API for apps | built for server modals (§5.9) |
| Message queue / `WndProc` | none as a public message API: the server routes events to the owning compartment, and each app runs its own event loop (`apps/lib/app.h`) | **absent** |
| Child controls / `WM_COMMAND` | `userspace/gui/ctrl.h` (`ctrl_list_t`: type, id, rect, state, Tab order, hit test, activation) used by the Calculator app | **built** (model + one consumer) |
| Non-client frame | `chrome.h` (24 px caption, 3 px border, Close/Maximize/Minimize buttons, title), painted by `gui_hw.c` | built; border resize + maximize (§5.6) |
| Menus | `gui/menu.h` model (4 bars, 12 rows, 16-byte labels, 16-bit command ids) painted and hit-tested by the server; Editor and Paint declare their bars | built, per window |
| Dialogs | modal Run box, common message box and common file dialog (open/save over the fixed explorer tree), all server-owned registry modals (§5.9, §5.12); Editor Save As uses it | built |
| Common controls | `ctrl.h` for dialog controls; the apps' `app_button`, `app_bevel` and `app_text` helpers paint them | partial |
| `explorer.exe` shell + taskbar | in-server desktop, taskbar and Start menu; File System, Trash and every application are separate compartments, one taskbar button per open window | built, mixed |
| Shell namespace (COM) | fixed `ex_nodes[12]` model with delete/restore LIFO | simplified |
| Clipboard | server-owned text string in `gui_hw.c` (`GUI_RPC_CLIP_SET/GET`, 512 bytes), broadcast `GUI_EV_CLIPBOARD`; Character Map, Editor (Ctrl+C/V, Edit menu) and Browser copy into it, the console pastes with Ctrl+V | built (text) |
| Drag and drop | none | **absent** |
| GDI DC + objects + regions | `surf.h` surfaces + `surf_fill_rect`/`surf_line`/`surf_ellipse` + `rect.h` clip checks | simplified |
| Offscreen window surfaces | on-demand first-fit surfaces in `surf.h` (a window asks for its exact pixels, up to 800×570) | built; live resize reallocates (§5.6) |
| Direct-to-screen painting with a clip box | none: windows paint into their own surface and the compositor copies | **absent** |
| Window stations / desktops | one qube 0 desktop per display server | absent |
| Hooks / accelerators / MDI | none; Alt+Tab and Alt+F4 are hard-coded in `gui_hw.c` | partial |

## 5. What this reference changed in the code

Four increments were driven by the Win98 evidence rather than by taste:

1. **Child controls (`gui/ctrl.h`).** The calculator's 23 key buttons are now
   control records with class, id, rectangle, state and Tab order. Painting
   walks the list, hit-testing asks the list, and Tab/Shift+Tab/Space follow
   the dialog keyboard model. This is the `comctl32`-above-USER shape at the
   scale of this desktop: the control layer owns geometry and state, the
   server owns pixels. Pinned by `tests/test_ctrl.c`.
2. **One taskbar button per open window.** The button strip now divides the
   fixed space between the Start button and the notification area by the
   number of open windows (capped at the classic 110 px), so all eight
   windows are reachable instead of only the first four. Geometry lives in
   `chrome.h` and is pinned by `tests/test_gui.c`.
3. **Measured dialog metrics (`chrome.h`).** The Run box's buttons are
   75 × 23 px, inset 9 px from the frame with a 6 px gap, taken from the
   shell32 `Run` template and the comdlg32 common dialogs (§2.8) instead of
   ad-hoc numbers. `tests/test_gui.c` pins all four values.
4. **Exactly one active caption.** The terminal is a desktop surface, not a
   WM window, so its title band is painted with the desktop frame. It now
   tracks `wm_focused()` the way `lfb_window()` does, so the console greys
   out while an application owns the keyboard.
5. **Per-window menus and a common message box.** `notepad.exe`'s menu
   template supplies the four-bar shape and the checked/grayed idiom, and
   `user32`'s WindowMetrics menu height (−285 twips ≈ 19 px, rounded up by
   the 16 px cell) fixes the 20 px band. The band is non-client, so the
   outer window grows while the client stays 392×231 (Editor) and
   400×300 (Paint). An app sends one compact record per bar/row
   (`gui/menu.h`); the server owns the titles, popup, hover, arrows,
   Esc/Enter, mnemonics and Alt+letter, and answers with `GUI_EV_COMMAND`
   carrying the id — the `WM_COMMAND` message shape §7 asks for. Message
   boxes reuse the Run box's server-owned modal and answer with
   `GUI_EV_MBOX`. Pinned by `tests/test_menu.c` and `tests/test_gui.c`.
6. **Live resize (`WM_SIZE`-shaped).** Two entry points, one server path.
   An app asks with `GUI_RPC_WM_RESIZE` (client size packed `cw<<16|ch`);
   the server clamps it to the frame minimums and the work-area caps, fits
   the outer rect inside the frame, pre-checks the surface pool when the
   client grows, reallocates with rollback, preserves the old pixels
   across the reallocation (temp-slot stash; only newly exposed strips
   take the clear colour, §5.8), and replies with the granted size
   (`GUI_R_DENY` when the pool cannot grant it). The user drags a frame
   border (left/right/bottom, corners; the top edge is caption) through
   `wm_resize_edge`/`wm_resize_drag`, and the surface is reallocated in
   lockstep so the compositor never blits past the block; the release
   re-sends the final `GUI_EV_SIZE` because a fast drag can fill a slow
   app's event queue. Every app handles `GUI_EV_SIZE`: list/page apps
   (Editor, File System, Trash, Browser, Paint) stretch to `app.cw/ch`
   with whole-row counts recomputed (`ex_rows`, `tr_rows`,
   `br_page_rows`, `pa_canvas_h`); fixed-content apps (Calculator,
   Minesweeper, Solitaire, Character Map) centre their natural layout on
   a face/felt surround. Paint additionally keeps its drawing: the
   preserved overlap stays and only the new canvas strips are blanked.
   Pinned by `tests/test_gui.c`, `tests/test_compositor.c`,
   `tests/test_app_batch.c`, `tests/test_explorer.c` and `tests/test_apps.c`.
7. **Maximize on the resize path.** The third caption button (square
   glyph; two-square restore glyph while maximized) and a caption
   double-click (500 ms on the RTC when one answers, else the
   desktop-icon second-press rule; same-caption presses only, cleared by
   a real drag) toggle the window between its saved rect and the whole
   work area (`0, 0, GUI_W, CHROME_WORK_H`). The toggle runs the same
   `gui_window_apply_rect` as the RPC and the border drag, so a pool
   refusal changes nothing; `wm_commit_maximize` records the flag and the
   restore rect only after the new rect was granted. A maximized window
   cannot be border-dragged or title-dragged, and a plain resize of one
   (RPC) clears the maximized flag, as 98 unmaximizes on a move. Pinned
   by `tests/test_gui.c` (button geometry/hit) and
   `tests/test_compositor.c` (target/commit/restore).
8. **Preserved pixels and a pool-backed console.** Resize used to clear
   the new surface, so Paint lost its drawing and the console could not
   resize at all (its 640×400 store lived in the desktop surface, which
   is also why moving it needed a wallpaper-substitution hack in the
   desktop blit). The pool gained a temp slot (`SURF_TMP_ID`): apply_rect
   stashes the old client there before freeing it, copies the overlap
   into the new block, and clears only the exposed strips (page colour;
   `con_bg` for the console) — falling back to a whole clear only when
   the temp alloc fails. The console (id 9) became an ordinary
   SURF_N window: its text painters write its surface and mark
   `frame_dirty`, `lfb_window` blits it like every app, the desktop
   substitution is gone, and it resizes/maximizes through the same path.
   Its text grid stays 640×400 cells in a larger client. Pinned by
   `tests/test_gui.c` (temp slot, console slot).
9. **Window-class registry for chrome-owned windows.** The Run dialog and
   the message box were hand-branched in five places (two press sites, key
   routing, right-press guard, paint order). They are now rows in one
   descriptor table (`chrome_win.h` shape, `gui_hw.c` table): open test,
   paint, press, key, and an `over_taskbar` flag preserving the message
   box's swallow-the-taskbar vs the Run dialog's taskbar-stays-live
   split. Dispatch scans topmost-first; paint walks the table in order.
   Adding the file dialog is one row plus its painters. The Start panel
   and menu popups stay out (non-modal overlays). Selection logic pinned
   by `tests/test_gui.c`.
10. **Message shapes completed.** `GUI_EV_PAINT` (the WM_PAINT shape) is
    sent when a resize fell back to a cleared surface — so Paint, which
    otherwise keeps its drawing across a resize, knows to repaint whole —
    and when a minimized window is restored. Takes effect
    `GUI_EV_KEYDOWN` as the documented alias of `GUI_EV_KEY` (wParam =
    code, lParam = value/mods); with `GUI_EV_COMMAND` by id (§5.5) and
    `GUI_EV_SIZE` (§5.6) the four Win98 message shapes exist on the wire.
    Pinned by `tests/test_gui.c`.
11. **Clipboard service.** One 512-byte text string in the server:
    `GUI_RPC_CLIP_SET` in 16-byte chunks (the WM_MSG shape, commit on the
    last chunk, then `GUI_EV_CLIPBOARD` broadcast to every client owner),
    `GUI_RPC_CLIP_GET` in 6-byte replies with the total in the top 16
    bits. Character Map's Copy now really copies (it used to type glyphs
    into the console); Editor copies/pastes the whole page (Ctrl+C/V and
    the Edit menu, previously greyed out); Browser Ctrl+C copies the URL;
    with no client focused, Ctrl+V types the clipboard at the console
    prompt through the ordinary key path. Client helpers `app_clip_set/
    app_clip_get` in `apps/lib/app.h`, pinned by `tests/test_app_batch.c`
    (chunking, MORE flags, GET offsets, empty clipboard) and
    `tests/test_gui.c` (wire values).
12. **Common file dialog.** The registry's third modal (§5.9): the fixed
    explorer tree as a folder list (click a folder to enter it, Up button
    to leave, arrows/click select a file into the name field), Accept
    resolving the field against the current folder (bare names join the
    folder path; Open accepts only live files here, Save any name).
    `GUI_RPC_FILEDLG` opens it (refused while any modal is up), the answer
    is `GUI_EV_FILEDLG`, the path is fetched with `GUI_RPC_FILEDLG_GET`.
    Editor's Save As (previously greyed out) uses it: the chosen path
    becomes the document's name — caption included — and Save writes
    there by the same hex-typed `write -x` path. There is no contents
    read-back service yet, so Open returns a name an app must still open
    itself; the dialog exists for the naming half, which is the half the
    fixed tree can honestly show. Geometry pinned by `tests/test_gui.c`.
13. **File-contents readback.** There is still no read service — the
    shell owns the only file table and apps cannot IPC into it — so the
    display server reads through the console it already renders:
    `GUI_RPC_FILE_READ` carries a path (CLIP-shaped chunks), the server
    types the shell applet's new `cat -x <path>` hex mode at the prompt,
    and a shadow of the console grid (plus rows scrolled off during the
    capture) is scanned for the `MOONREAD` marker pair and decoded
    (`gui/readback.h`, host-pinned). `GUI_EV_FILEREAD` answers, bytes come
    back over `GUI_RPC_FILE_READ_GET`. Editor's Open… completes the loop:
    dialog → readback → document, named by its path, with a message box
    on failure. Costs, honestly: the typed command and its hex scroll
    through the user's terminal, one capture runs at a time, and the
    budget is the shell table's own 1024-byte file cap.

## 6. What is deliberately not copied

- **The 16-bit/32-bit thunk split.** It was a migration artifact, not a
  design goal. MoonlightOS keeps one 64-bit userspace.
- **Per-window offscreen surfaces are a MoonlightOS choice.** Win98 paints
  through a DC into the screen with a clip box; this server keeps per-window
  surfaces because it makes occlusion and damage exact and lets the desktop
  retain pixels under windows. The surfaces are allocated on demand from a
  first-fit pool (`surf.h`), so a window is no longer capped at 400×300.
  Resize reallocates the surface (§5.6) and preserves the overlapping
  pixels (§5.8); only newly exposed strips are cleared, and apps relayout
  from `GUI_EV_SIZE` on top of the preserved content.
- **Registry-backed shell policy.** MoonlightOS has no registry; the shell
  model is compiled in (`chrome.h`, `explorer.h`). That is honest for the
  current feature set but is the reason per-user folders/settings do not
  exist.
- **COM.** The shell namespace is a small fixed table, not `IShellFolder`.
  A real namespace needs a VFS-backed enumerator and a stable object model.

## 7. Next steps this reference argues for

All four increments this list carried are built: the window-class
registry (§5.9), the message shapes (§5.10), the clipboard service
(§5.11) and the common file dialog (§5.12) — and the readback that
makes its Open mode load (§5.13). What remains on the table
is deliberately not Win98-shaped: a real read service in place of the
console capture, clipboard format lists beyond text, and
drag-and-drop. Each would be its own increment, argued on its own
evidence rather than by analogy.
