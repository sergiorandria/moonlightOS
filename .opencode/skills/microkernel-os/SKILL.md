---
name: Microkernel OS and Desktop Apps
description: |
  Build and extend a microkernel operating system and the desktop that runs on
  it. Covers privilege and capability boundaries, IPC, ELF loading, driver
  ownership, the one-writer framebuffer/display-server rule, window managers,
  chrome geometry, child controls, shell policy, input, damage and double
  buffering, plus the host-test and QEMU-probe evidence each change needs. Use
  when writing or reviewing kernel mechanisms, userspace services, display
  servers, window managers, desktop applications, taskbars, menus, dialogs, or
  when porting a GUI architecture (Windows USER, X11, Wayland) into a small OS
  such as MoonlightOS.
---

# Microkernel OS and Desktop Apps

This skill is a working method, not a catalogue. The bias is toward small,
testable increments: a pure model first, exactly one owner per piece of
hardware, and an end-to-end probe for every claim a marker or screenshot is
supposed to prove.

MoonlightOS is the reference implementation in this repository. Where a rule
says "MoonlightOS does X", treat it as evidence from a working system, not as a
requirement for every kernel. Adapt names and sizes; keep the invariants.

## Use this skill when

- Adding a kernel mechanism: capabilities, IPC, scheduling, traps, page tables,
  frames, ELF loading, timers, MMIO/DMA, power.
- Adding a userspace service: display server, shell, VFS, network, package
  manager.
- Adding a desktop feature: window management, chrome, controls, taskbar, Start
  menu, dialogs, input, apps.
- Deciding where a feature belongs, or reviewing a change that crosses layers.
- Reconstructing another OS's GUI architecture and re-implementing its ideas
  without pretending to be binary-compatible.

Do not use this skill for ordinary application-layer web/UI work; it is about
the OS and its native desktop stack.

## First question: which layer owns it?

Classify before coding. Most bugs come from two layers believing they own the
same thing.

| Concern | Owner | Never |
|---|---|---|
| Device registers, DMA, IRQ acknowledgement | one kernel-mapped driver/service | two threads touching the same MMIO page |
| Memory, address spaces, capabilities, IPC delivery | kernel mechanism | a server inventing its own frame allocator |
| Policy (which window is on top, which folder is open) | userspace model | hiding policy in the kernel |
| Scanout framebuffer | exactly one display server | an app or shell writing LFB pixels |
| Window pixels | the app's own surface | apps painting other windows or chrome |
| Chrome geometry, hit-test rectangles | one shared geometry header/model | duplicating constants in paint and hit-test code |
| Input routing, focus | window manager | each app reading the raw device |

If a change adds a second event loop, a second toolkit, a second allocator, or
a second writer for anything, stop and redesign it as an extension of the
existing layer.

## Non-negotiable invariants

1. **One writer per hardware resource.** The kernel maps the page; exactly one
   thread or service owns it. Publish that in the architecture doc. A second
   writer is a correctness bug even if it "works" today.
2. **W^X and least privilege.** Kernel text RX, data RW/NX, user text RX, user
   data/stacks RW. Do not map a device page writable when the consumer only
   reads it. Do not give a service a capability it never uses.
3. **Fail closed.** A missing toolchain, device, or initrd entry produces a
   SKIP or a clear failure marker, never a silent pass. A half-initialised
   service must not advertise readiness.
4. **Freestanding rules.** No libc, no `malloc`, no hidden globals with
   constructors, no floating point unless the ABI and trap path support it.
   Every loop over untrusted or variable data has an explicit bound.
5. **Geometry and bounds are compile-time facts.** Use `_Static_assert` for
   "this window fits its surface", "this table fits its arena", "this id range
   matches the array".
6. **A test must be able to fail.** A probe that greps a message the code
   prints unconditionally is not evidence. Prefer assertions on observable
   state (pixels, command output, a value only the happy path can produce).
7. **Docs describe the code that exists.** Measured numbers and markers only;
   no "supports X" if X is a stub. Record limitations where a reader will hit
   them.

## Workflow for any change

1. **Locate the owner.** Read the layer's header/model and its tests before
   editing. If ownership is unclear, write it down first.
2. **Model first.** Put the logic in a pure, allocation-free header that host
   C can compile: geometry, hit testing, state machines, routing tables,
   parsers, capability decisions. No MMIO, no globals, no OS headers.
3. **Pin it on the host.** A test that runs with `gcc -Wall -Wextra -Werror`
   covers boundaries, reject cases, wraparound, and full-table exhaustion.
4. **Wire one consumer.** Add the smallest real user of the model. Do not wire
   five screens at once; each consumer is a place the model can be wrong.
5. **Assert the physical bounds.** Window fits surface, surface fits arena,
   id fits table, character fits cell, packet fits queue. Prefer a build error
   to a runtime clamp.
6. **Build both worlds.** Host tests and the target (freestanding, cross
   compiler, `-Werror`). A header that only compiles in one is not finished.
7. **Probe end-to-end.** Drive the real input path (keyboard/mouse/virtio),
   capture the framebuffer or serial output, and fail on kernel faults. See
   `references/testing-and-evidence.md`.
8. **Run the project gate.** Read every SKIP. Record it honestly in the final
   report: `EXIT=0` with a SKIP is not a full PASS.
9. **Commit one concern.** Path-scoped adds, conventional message, no unrelated
   grab-bag. If a file is already dirty with other work, do not sweep it into
   your commit; say so and let the owner decide.

## Microkernel patterns

Detailed checklist: `references/microkernel-checklist.md`.

- **Mechanism, not policy.** The kernel should be able to say "this endpoint
  delivered this message to this thread" without knowing what a window is.
- **Capabilities are handles, not ambient authority.** Mint narrowly, grant
  explicitly, revoke and unmap on teardown. Test the deny path, not only the
  allow path.
- **IPC is addressed and bounded.** Fixed message words, explicit reply path,
  queue limits, no blocking forever on a dead peer. A timeout or a closed
  endpoint is a normal result, not a crash.
- **ELF loading is validation.** Reject bad headers, W+X segments, out-of-range
  entry points, and pages that exceed the file/BSS clamp. Loader code is a
  parser and deserves hostile-input tests.
- **Frames and arenas are explicit.** A device arena mapped only into one
  thread is better than a general allocator when the consumer is one server.
  Document every physical range and assert the map bounds.
- **Drivers are services.** Prefer virtio/PCI with negotiated features, IRQ
  notification, and a single owner. Polling is a fallback, not the design.
- **Time is an event, not a busy loop.** Idle cost should be one wake per
  visible change, not a spin. A clock wake bit or a timer queue beats polling
  in `main`.
- **Boot markers are a contract.** Each subsystem prints one stable line when
  it is actually ready. The probe fails when a marker is missing. Keep trace
  noise out of the terminal; put per-event detail behind a log level.
- **Freestanding C is a discipline.** No libc, no implicit literals in U-mode
  payloads where the linker layout forbids a rodata section, no unbounded
  `while (*p++)`. Prefer explicit lengths.

## Desktop stack patterns

Detailed contract and Win98 case study: `references/desktop-app-contract.md`.

### Layers

```
hardware
  └─ kernel: maps LFB, ECAM, device pages; no pixel code
       └─ display server: owns LFB, compositor arena, chrome, input routing
            ├─ shell policy: desktop, taskbar, Start menu, dialogs
            └─ apps: own a client surface, never the LFB
```

The shell and the window manager use the same window/control model as apps.
Win98 ships the shell as a separate USER32 client; a small system may keep the
shell inside the display server, but it must not get private pixel or
hit-test paths that apps cannot use. If the shell bypasses the model, or the
window manager is special-cased into the pixel blitter, the layering has
regressed.

### Window manager

- A window is an outer rectangle plus a client rectangle. The manager owns
  z-order, focus, occlusion, minimize/restore, drag clamping, and hit-testing.
- Keep the manager pure (`wm.h`/`compositor.c`): it returns geometry and
  decisions; it paints nothing.
- Do not expose a slot id as if it were a stable window id unless the slot is
  the id. If a strip or list shows open windows, map list index to id
  explicitly, or a closed window shifts every later press onto the wrong one.
- Fixed-slot surfaces are a valid simplification, but then **resize/maximize
  does not exist**. A bigger window has no backing surface. Add `WM_SIZE`-aware
  layout to every app before advertising resize.

### Chrome and hit-testing

- One header owns palette, border, caption, button rectangles, taskbar bands,
  menu rows, and work area. Paint and hit-test call the same functions. If a
  rectangle is written twice, the second copy will drift.
- Non-client geometry is the manager's job: caption height, border width,
  client origin, close/minimize buttons, drag region.
- Pressed/raised/sunken states are the same rectangle with an inverted bevel;
  never a second rectangle.

### Controls

- A control is a model record: class, caller id, rectangle, label pointer,
  flags, and (for check/radio) state. The list owns hit-testing (topmost wins),
  Tab/Shift+Tab order (skip statics and disabled), press state, and activation
  that reports the id like `WM_COMMAND`.
- Paint walks the list; hit-test asks the list. That is how the focus ring and
  the press stay consistent.
- Labels are borrowed pointers. If the caption comes from a function returning
  a shared static buffer, copy it into caller-owned storage. Do not store the
  transient pointer.
- A control layer is not a toolkit: it sits above the window manager and below
  the app's paint code. Adding its own window tree or event loop is the
  architectural regression.

### Shell policy

- Desktop icons, taskbar buttons, Start-menu rows, and file lists are policy
  models with paint/hit agreement, not hard-coded branches spread through the
  input handler.
- One table maps a row/index to an action; paint, hit-test, and activation read
  it. A row cannot look like "Restart" and do something else.
- The shell is unprivileged. It asks the power service to halt/reboot; it does
  not issue the machine instruction itself.
- Persistent shell state (folders, settings) belongs in a documented store. If
  there is no registry/VFS yet, compile the model in and say so.

### Painting and damage

- Double buffer: compose into a back frame, then flip once. Never paint into
  the buffer being scanned out.
- A pointer painted into the frame (not a save-under patch) cannot be left
  behind after a flip. Mouse-only motion still needs a present.
- Prefer damage bands and occlusion-aware composition; do not repaint the whole
  screen for a console line.
- Keep the framebuffer path fail-closed. If the display did not bind, print the
  failure marker and stop; do not draw into unmapped memory.

### Input

- One input owner reads the device, translates keycodes, and routes by region
  (taskbar, menu, window, client).
- Modifiers and shortcuts are state, not per-key hacks. Consume desktop
  shortcuts (Alt+Tab, Alt+F4) before the console sees them.
- Text fields need a cursor, insertion, deletion, and a bounded buffer. Modal
  dialogs must take the keyboard away from the console while open.

### App recipe

1. A pure state model (`calc.h`, `mines.h`, `paint.h`) with no pixels.
2. A fixed client surface size, asserted against the window manager's cap.
3. A paint function that reads the model and the shared chrome/control geometry.
4. An input function that maps a point or key to a model operation, then dirties
   the frame.
5. A host test for the model (arithmetic, board rules, flood fill, undo).
6. A QEMU probe that opens it from the real menu, sends real keys/clicks, and
   checks the visible result.

## Porting a GUI architecture

When using another OS as the reference:

- Measure the artifact first (exports, imports, class-name strings, hashes).
  Do not infer what you can read.
- Separate what the binary proves from what you assume. State rejected formats
  (for example, a tool that cannot open 16-bit NE images) and keep the
  inference labelled.
- Copy the **shape**, not the compatibility. A control library above a window
  manager is a shape; a Win32 ABI is a product decision.
- Write down deliberate deviations. Fixed surfaces instead of DCs, no registry,
  no COM are acceptable choices only when the consequence is documented.

## Verification and evidence

Detailed harness: `references/testing-and-evidence.md`.

- **Host tests** for every pure model: boundary pixels, one-past-the-edge,
  empty/full tables, rejected additions, undo/restore, wraparound.
- **Static asserts** for all cross-layer geometry and table sizes.
- **QEMU probe** for the integrated feature: wait for a readiness marker, drive
  the monitor socket, capture a screenshot or serial tail, fail on any kernel
  fault, and assert the state change (not just that a window exists).
- **Two independent probes** are better than one: one for the app, one for the
  interaction (focus, keyboard, taskbar mapping).
- **Gate** the project's `verify.sh` (or equivalent). Missing CHERI/toolchain is
  a SKIP, not a PASS; say so in the report.
- **Docs** cite the test or probe that proves the claim. If the claim is only
  visual, say "verified by screenshot/probe", not "guaranteed".

## Quality bar and commits

- One concern per commit. Path-scoped `git add`. Conventional message.
- Do not revert or clean unrelated dirty files; treat them as the owner's work.
- If one file mixes your change with pre-existing work, do not sweep it in.
  Commit what is genuinely self-contained and report the rest.
- A commit must build and its tests must pass on its own. If it depends on
  uncommitted headers, it is not a commit yet.
- Docs are part of the change: update the architecture page when ownership,
  protocol, geometry, or a limitation changes.

## References and templates

- `references/microkernel-checklist.md` — per-mechanism questions, failure
  modes, and the deny-path tests to write.
- `references/desktop-app-contract.md` — window/control/paint/input contract,
  Win98 USER evidence, and the pitfalls that survive a rewrite.
- `references/testing-and-evidence.md` — host-test design, static asserts,
  QEMU monitor harness, honest reporting, commit hygiene.
- `templates/pure-model.h` — allocation-free model skeleton with fixed arrays
  and compile-time bounds.
- `templates/host-test.c` — boundary-first test harness for a pure model.
- `templates/qemu-probe.py` — marker wait, monitor input, screendump, fault
  check; standard library only.
