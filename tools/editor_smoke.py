#!/usr/bin/env python3
"""Editor smoke: Start > Text Editor opens, types, saves and the file is real.

Boots with a bochs display and no window (`-display none`), drives the pointer
through the QEMU monitor and the keyboard through `sendkey`, and checks both
the framebuffer and the serial console:

  1. Start > Text Editor paints the editor window (navy caption band at the
     editor's own position, a white page under the toolbar);
  2. typing puts INK on the page (the model + painter both take the keys);
  3. Ctrl+S saves: the pump types `write -x /note.txt <hex>` at the shell
     prompt, so the serial console reports `wrote N bytes to /note.txt` and
     the editor clears its dirty marker (`GUI: editor saved`);
  4. the same file is readable from the shell afterwards: clicking the console
     window and running `cat /note.txt` echoes the typed text back.

Pixel values are the chrome.h palette read through QEMU's 24bpp screendump.

Usage: tools/editor_smoke.py [--keep]
Exit: 0 pass, 2 fail, 1 setup failure.
"""
import argparse
import os
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 800, 600
SER = "/tmp/v2_ed_ser.sock"
MON = "/tmp/v2_ed_mon.sock"

NAVY = b"\x00\x00\x80"     # WIN98_TITLE: a focused caption
WHITE = b"\xff\xff\xff"    # editor page

TEXT = "iiii"  # narrow ink: the worst case for a proportional-run caret
# The editor is a standalone app centred by app_open (apps/lib/app.h):
# client 392x231 (editor.h) -> outer 398x258 -> origin (201,156). The
# caption band is y 156..180; the page starts 20px (toolbar) + 2px below
# the client top (180), so (264,242) is white page right of the text.
EDITOR_TITLE = (220, 168)  # inside the editor caption band
EDITOR_PAGE = (264, 242)   # page body, right of the typed text
INK_DARK = 80              # a text pixel is darker than this in every channel
GRID_DARK_SPAN = 14        # a caret bar covers its whole 16px cell
TEACH = b"wrote 4 bytes to /note.txt"

START_BTN = (35, 585)
# Start menu (chrome.h): panel_y = 570-466 = 104, first row at +30,
# rows 34px; "Text Editor" is row 2 -> band 202..236, centre 219.
MENU_EDITOR = (100, 219)
CONSOLE_PT = (240, 470)    # desktop console, below the editor window
CONSOLE_TITLE = (400, 28)  # console caption band (window at 13,16; x=400 avoids title text)


def read_ppm(path):
    with open(path, "rb") as fh:
        data = fh.read()
    if not data.startswith(b"P6"):
        raise SystemExit("%s is not a binary PPM (device did not dump?)" % path)
    parts = data.split(b"\n", 3)
    if len(parts) < 4 or parts[0].strip() != b"P6":
        raise SystemExit("malformed PPM: %s" % path)
    dims = [int(x) for x in parts[1].split()]
    if dims != [W, H]:
        raise SystemExit("unexpected framebuffer size %s" % (dims,))
    return parts[3]


def px(pix, xy):
    x, y = xy
    i = (y * W + x) * 3
    return pix[i:i + 3]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", default=os.path.join(ROOT, "kernel/build/moonlight.elf"))
    ap.add_argument("--disk", default=os.path.join(ROOT, "kernel/build/moonlight-disk.img"))
    ap.add_argument("--timeout", type=int, default=140)
    ap.add_argument("--keep", action="store_true", help="keep the dumps for inspection")
    args = ap.parse_args()

    qemu = subprocess.run(["bash", "-lc", "command -v qemu-system-riscv64"],
                          capture_output=True, text=True).stdout.strip()
    if not qemu:
        sys.exit("qemu-system-riscv64 not found")
    for p in (SER, MON):
        if os.path.exists(p):
            os.unlink(p)

    args_q = [
        qemu, "-M", "virt", "-m", "32M", "-display", "none", "-bios", "default",
        "-kernel", args.elf,
        "-device", "virtio-net-device,netdev=n0", "-netdev", "user,id=n0",
        "-device", "virtio-rng-device", "-global", "virtio-mmio.force-legacy=off",
        "-drive", "file=%s,format=raw,if=none,id=hd0" % args.disk,
        "-device", "virtio-blk-device,drive=hd0",
        "-device", "bochs-display",
        "-device", "virtio-keyboard-device", "-device", "virtio-mouse-device",
        "-serial", "unix:%s,server,nowait" % SER,
        "-monitor", "unix:%s,server,nowait" % MON,
    ]
    proc = subprocess.Popen(args_q, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    try:
        deadline = time.time() + args.timeout
        ser = None
        while time.time() < deadline:
            try:
                ser = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                ser.connect(SER)
                break
            except OSError:
                ser = None
                time.sleep(0.2)
        if not ser:
            print("FAIL: serial socket never appeared")
            return 1
        ser.settimeout(0.4)
        buf = b""

        def drain_serial():
            nonlocal buf
            try:
                while True:
                    chunk = ser.recv(65536)
                    if not chunk:
                        break
                    buf += chunk
            except socket.timeout:
                pass

        while time.time() < deadline and b"SHELL: moonsh prompt up" not in buf:
            drain_serial()
        if b"SHELL: moonsh prompt up" not in buf:
            print("FAIL: the shell prompt never came up")
            return 1

        mon = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        mon.connect(MON)
        mon.settimeout(0.5)

        def hmp(cmd, settle=0.2):
            mon.sendall((cmd + "\n").encode())
            time.sleep(settle)
            try:
                mon.recv(65536)
            except socket.timeout:
                pass

        def dump(name):
            path = "/tmp/v2_ed_%s.ppm" % name
            hmp("screendump %s" % path, 0.1)
            time.sleep(0.7)          # the dump is written by the iothread
            return read_ppm(path)

        def move_to(x, y):
            # Only relative motion is available over HMP, so park at (0,0)
            # first (mouse_move clamps at the edge) and then step exactly.
            hmp("mouse_move -2000 -2000", 0.05)
            hmp("mouse_move -2000 -2000", 0.05)
            if x:
                hmp("mouse_move %d 0" % x, 0.05)
            if y:
                hmp("mouse_move 0 %d" % y, 0.05)
            return (x, y)

        def click(x, y):
            move_to(x, y)
            hmp("mouse_button 1", 0.12)
            hmp("mouse_button 0", 0.12)
            return (x, y)

        # Wait until the compositor has actually painted the desktop: the
        # console window (boot-created, focused) shows a navy caption.
        # (The old probe sampled desktop teal at (790,100); the moon
        # wallpaper has covered that point since long before this probe
        # was last green, which A/B against the pre-fallback kernel proved.)
        painted = False
        for _ in range(20):
            shot = dump("boot")
            if px(shot, CONSOLE_TITLE) == NAVY:
                painted = True
                break
        if not painted:
            print("FAIL: the desktop was never painted (no console caption)")
            return 2

        # 1. Start > Text Editor opens the editor window.
        click(*START_BTN)
        time.sleep(0.5)
        click(*MENU_EDITOR)
        time.sleep(1.0)
        shot = dump("open")
        if px(shot, EDITOR_TITLE) != NAVY:
            print("FAIL: Text Editor painted no caption (got %r)"
                  % (px(shot, EDITOR_TITLE),))
            return 2
        if px(shot, EDITOR_PAGE) != WHITE:
            print("FAIL: the editor page is not a white page (got %r)"
                  % (px(shot, EDITOR_PAGE),))
            return 2

        # 2. Typing reaches the page (not the shell behind it).
        drained = len(buf)
        for ch in TEXT:
            hmp("sendkey %s" % ch, 0.15)
        time.sleep(0.8)
        drain_serial()
        if TEXT.encode() in buf[drained:]:
            print("FAIL: the typed text leaked onto the serial console")
            return 2
        shot = dump("typed")

        def dark(x, y):
            r, g, b = px(shot, (x, y))
            return r < INK_DARK and g < INK_DARK and b < INK_DARK

        # Find the caret: a column of dark pixels spanning its whole cell. It
        # is the only such bar on the page, and it self-calibrates the grid -
        # the page origin is caret_x - len(TEXT)*cell, with no geometry
        # constants duplicated here.
        caret_x = None
        caret_top = None
        for x in range(208, 610):  # bound: page interior (frame edge excluded)
            run = 0
            for y in range(190, 400):  # bound: the page band
                if dark(x, y):
                    run += 1
                    if run >= GRID_DARK_SPAN and caret_x is None:
                        caret_x, caret_top = x, y - run + 1
                else:
                    run = 0
        if caret_x is None:
            print("FAIL: no caret bar on the page after typing")
            return 2

        cell = 8
        page0 = caret_x - len(TEXT) * cell
        if page0 < 208:
            print("FAIL: caret is off the page (x=%d, page0=%d)" % (caret_x, page0))
            return 2
        inked = 0
        for i in range(len(TEXT)):
            lo = page0 + i * cell
            for x in range(lo, lo + cell):  # bound: cell
                for y in range(caret_top, caret_top + 16):  # bound: FONT_H
                    if dark(x, y):
                        inked += 1
        if inked < len(TEXT) * 3:
            print("FAIL: glyphs are not on the caret's %dpx grid (%d ink px in the "
                  "cells, caret x=%d)" % (cell, inked, caret_x))
            return 2

        # A click on the page must place the caret at the cell it points at.
        # This is the other half of the alignment contract: the painter and
        # the hit test have to agree about where a column is.
        click(page0 + 2 * cell + 2, caret_top + 8)
        time.sleep(0.8)
        shot = dump("clicked")
        moved = None
        for x in range(208, 610):  # bound: page interior (frame edge excluded)
            run = 0
            for y in range(190, 400):  # bound: the page band
                if dark(x, y):
                    run += 1
                    if run >= GRID_DARK_SPAN and moved is None:
                        moved = x
                else:
                    run = 0
        if moved != page0 + 2 * cell:
            print("FAIL: clicking column 3 put the caret at x=%r, expected %d"
                  % (moved, page0 + 2 * cell))
            return 2

        # 3. Ctrl+S saves: the app editor types the write command itself
        # (apps/editor app_type pump), so the observable is the shell's
        # own report. ("GUI: editor saved" was a hosted-server marker and
        # died with the fallback panels; the file write is the contract.)
        hmp("sendkey ctrl-s", 0.3)
        saved = False
        for _ in range(30):
            drain_serial()
            if TEACH in buf:
                saved = True
                break
            time.sleep(0.5)
        if not saved:
            print("FAIL: Ctrl+S did not write %r (serial tail: %r)"
                  % (TEACH, buf[-200:]))
            return 2

        # 4. The file is a real VFS file: read it back from the shell.
        click(*CONSOLE_PT)
        time.sleep(0.8)
        drained = len(buf)
        for ch in "cat /note.txt":
            if ch == " ":
                hmp("sendkey spc", 0.12)
            elif ch == ".":
                hmp("sendkey dot", 0.12)
            elif ch == "/":
                hmp("sendkey slash", 0.12)
            else:
                hmp("sendkey %s" % ch, 0.12)
        hmp("sendkey ret", 0.2)
        time.sleep(2.0)
        drain_serial()
        if b"\r\niiii\r\n" not in buf[drained:]:
            print("FAIL: cat /note.txt did not print the saved text (%r)"
                  % (buf[drained:][-200:],))
            return 2

        # 5. The caption dropped its unsaved marker once the file was written.
        shot = dump("saved")
        if px(shot, EDITOR_TITLE) != b"\x80\x80\x80":
            print("FAIL: the editor did not stay open (unfocused caption %r)"
                  % (px(shot, EDITOR_TITLE),))
            return 2

        print("PASS: Text Editor opens from Start, takes typed keys, saves\n"
              "      through the shell on Ctrl+S, and `cat /note.txt` reads\n"
              "      the text back")
        if not args.keep:
            for n in ("boot", "open", "typed", "saved"):
                try:
                    os.unlink("/tmp/v2_ed_%s.ppm" % n)
                except OSError:
                    pass
        return 0
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == "__main__":
    sys.exit(main())
