# Testing and evidence

A feature is not done when it compiles. It is done when a check that can fail
passes, the check runs in the project gate, and the docs say exactly what was
proven. This file is the evidence discipline, independent of language.

## 1. The test pyramid for an OS

| Level | Runs on | Proves | Cost |
|---|---|---|---|
| Pure model tests | host `gcc`/`clang` | geometry, state machines, parsers, routing, caps | seconds |
| Static asserts | both compilers | cross-layer sizes, table bounds, id ranges | free |
| Cross build | target compiler, `-Werror` | freestanding headers, ABI, no libc leakage | seconds |
| Boot smoke | QEMU/serial | services start, markers, isolation | tens of seconds |
| Interaction probe | QEMU monitor + framebuffer | the feature responds to real input | a minute |
| Project gate | `tools/verify.sh` or equivalent | every above, consistently | minutes |

Push logic down to the cheapest level. A pixel-level KAT cannot replace a pure
geometry test, and a pure test cannot prove the framebuffer was programmed.

## 2. Host tests for pure models

Design tests around **failure**, not around a happy path:

- boundary-exact hit tests: first pixel, last pixel, one past each edge;
- empty and full tables, then one more insertion;
- duplicate/overlapping rectangles (topmost must win);
- rejected additions leave the model unchanged;
- disabled/hidden items are invisible to both pointer and keyboard;
- wraparound in Tab order;
- state resets, toggles, and peer clearing (radio groups);
- parsers with truncated, oversized, and adversarial input.

Template: `templates/host-test.c`.

Rules:

- Compile with `-Wall -Wextra -Werror`. Warnings are defects in new code.
- Test the public header, not internals. If a test needs a private hook, the
  model boundary is wrong.
- One test binary per model concern; keep them fast enough to run on every
  change.
- Never assert only "not null" or "returned something". Assert the value.
- If a test would still pass when the feature is deleted, it is not a test.

## 3. Static asserts

Use compile-time assertions for anything a reviewer would otherwise have to
recompute:

```c
_Static_assert(CTRL_MAX >= KEYS, "every key needs a control");
_Static_assert(WIN_W <= WM_MAX_W, "window must fit a manager surface");
_Static_assert(WIN_H <= CHROME_WORK_H, "window must fit the work area");
_Static_assert(sizeof(table) / sizeof(table[0]) == MENU_ROWS, "row table drift");
```

Also assert:

- id range (0..N-1) matches the table;
- a bitmap/colour format matches the hardware (bytes per pixel, stride);
- a message has at most the transport's word count;
- a generated blob matches its source list (see regeneration checks).

## 4. Cross build

- Build with the real target compiler and flags, not the host compiler only.
- Keep freestanding: no libc, no implicit runtime helpers, no floating point
  unless the trap handler implements it.
- If the project bans a rodata section in a U-mode payload, verify the object
  has none; a string literal in the wrong file must fail the gate.
- Fix warnings; do not silence them with a blanket flag for new code.

## 5. QEMU interaction probe

A probe must drive the system the way a user does and assert a state change.

### Boot and marker wait

1. Start QEMU with a serial log file and a monitor socket
   (`-monitor unix:/tmp/probe.sock,server,nowait`).
2. Poll the log for a readiness marker that the service prints only after it
   can serve requests. Use a timeout and kill on failure.
3. Refuse to run if the marker is missing; do not proceed on a half-booted
   guest.

### Input through the monitor

Common commands (QEMU human monitor):

```
sendkey ctrl-esc
sendkey tab
sendkey spc
mouse_move -2000 -2000
mouse_button 1
screendump /tmp/probe.ppm
```

`mouse_move` is relative; track the pointer by accumulating deltas from a known
home position (`-2000 -2000` pins it to the top-left on most builds). `sendkey`
names keysym-like names (`ret`, `spc`, `tab`, `esc`, `down`).

### Assertions

- Capture before/after screenshots and compare the region that must change, or
  read a value the shell prints only on success.
- Fail on kernel fault lines (`[fault]`, panic, reset loop), except a fault the
  test deliberately injects. Exclude the deliberate case by address, not by
  ignoring the whole log.
- A screenshot alone proves "something was painted". Pair it with a text or
  state assertion wherever possible.

Template: `templates/qemu-probe.py`.

### Display specifics

- With Bochs/QEMU display, `screendump` writes PPM. Convert to PNG for humans;
  parse the PPM for assertions.
- If the OS flips between two VRAM frames, a screenshot captures the frame
  being scanned out. Take it after a present, not mid-compose.
- A pointer save-under bug may only appear on the second frame; probe motion
  twice, not once.

## 6. Marker discipline

Good markers are conditional:

```c
if (init_ok)
    log("GUI: desktop ready");
else
    log("GUI: display bind failed");
```

Bad evidence:

```c
log("GUI: desktop ready");   /* printed unconditionally, so the grep always passes */
```

Rules:

- One readiness marker per subsystem, printed after the last dependency.
- A failure marker is distinct and also asserted (the gate should reject the
  failure line).
- Renaming a marker updates every gate/probe in the same commit.
- Trace-level detail is not a marker; keep it behind a log level.

## 7. Honest reporting

- `EXIT=0` with a `SKIP` (missing toolchain, no device, no QEMU) is **PARTIAL**,
  not PASS. Say which check was skipped and why.
- Distinguish:
  - **observed**: measured on the artifact;
  - **derived**: follows from code/tests;
  - **inferred**: plausible but not measured.
- A doc sentence such as "supports resize" is a claim. Cite the test or probe
  that proves it, or write "not implemented".
- Record artifact hashes/versions when reverse-engineering: a screenshot of a
  different build is not evidence.

## 8. Generated files

- Generated blobs (initrd, tables) are build products but often committed for a
  standalone build. Regenerate them from the current sources and require the
  regeneration to be a byte-identical no-op in the gate.
- Never hand-edit a generated file; fix the generator.
- Commit the regenerated blob with the source change that altered it. A blob
  that lags its input is a reproducibility bug.

## 9. Commit hygiene when the tree is dirty

- Stage paths or hunks for one concern only.
- If a file mixes your work with pre-existing changes, do not commit the whole
  file just because it is convenient. Commit self-contained files and report
  the entangled ones.
- A commit must build by itself: no references to headers or blobs that only
  exist in the working tree.
- Conventional message: what changed and why, not a file list.
- Do not revert unrelated work to make your diff smaller.

## 10. Feature completion checklist

- [ ] Pure model + host test (boundaries and rejects).
- [ ] Static asserts for cross-layer sizes.
- [ ] One real consumer wired.
- [ ] Cross build warning-free.
- [ ] Boot marker conditional and asserted by the gate.
- [ ] Interaction probe: open, act, assert, no faults.
- [ ] Gate run; SKIPs reported.
- [ ] Docs updated with measured facts and limitations.
- [ ] Commit is one concern and builds alone.
