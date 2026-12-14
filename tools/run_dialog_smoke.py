#!/usr/bin/env python3
"""Run-dialog smoke: Start > Run... is modal and it actually launches.

Boots the image with a bochs display and no window (`-display none`), drives
the pointer through the QEMU monitor and the keyboard through `sendkey`, and
checks the framebuffer at each step:

  1. clicking Start paints the panel (navy caption band over the face grey);
  2. clicking "Run..." paints the dialog (navy title, white edit field);
  3. typing "explorer" puts INK in the field and puts nothing on the serial
     console - the dialog is modal, so a keystroke cannot leak into the TTY;
  4. Enter closes the dialog and opens My Computer (its navy caption band is
     at the app's own position), with whatever the dialog covered restored
     where the dialog was.

Pixel values are the chrome.h palette read through QEMU's 24bpp screendump.

Usage: tools/run_dialog_smoke.py [--keep]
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
SER = "/tmp/v2_run_ser.sock"
MON = "/tmp/v2_run_mon.sock"

NAVY = b"\x00\x00\x80"     # WIN98_TITLE
FACE = b"\xc0\xc0\xc0"     # WIN98_FACE
WHITE = b"\xff\xff\xff"    # edit field page / client page

# Desktop confirm: the boot console's focused caption band. The old probe
# sampled bare teal at (790,100), but the moon wallpaper has covered that
# point since long before this probe was last green. x=400 avoids the title
# text.
CONSOLE_TITLE = (400, 28)

# Start panel (chrome.h): panel_y = 570-466 = 104, head band 104..128, rows
# start at +30 and are 34 px; "Run..." is row 9 -> 440..474.
PANEL_HEAD = (180, 112)    # inside the panel caption band
PANEL_BODY = (10, 457)     # left margin of the Run row: face grey, no icon
RUN_ROW = (100, 457)       # centre of the "Run..." row (row 9)
DIALOG_TITLE = (240, 228)  # inside the dialog caption, left of any window
DIALOG_FIELD = (500, 285)  # empty right side of the edit field (text is left)
EXPLORER_TITLE = (396, 142)  # File System's caption band (outer 296,132)
EXPLORER_ROW1 = (302, 248)   # 2nd row band, left of the icon box (rows start at client y 64)
GREY = b"\x80\x80\x80"       # WIN98_TITLE_IN: an unfocused caption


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
    ap.add_argument("--timeout", type=int, default=120)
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

        # The socket client attaches a moment after QEMU starts, so early
        # boot lines can be gone. The prompt is the last thing the kernel
        # prints; the desktop is then confirmed from a screendump below
        # (a marker is not visible to us, a painted caption is).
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
            path = "/tmp/v2_run_%s.ppm" % name
            hmp("screendump %s" % path, 0.1)
            time.sleep(0.7)          # the dump is written by the iothread
            return read_ppm(path)

        def move_to(x, y, cur):
            # Only relative motion is available over HMP, so park at (0,0)
            # first (mouse_move clamps at the edge) and then step exactly.
            hmp("mouse_move -2000 -2000", 0.05)
            hmp("mouse_move -2000 -2000", 0.05)
            dx, dy = x, y
            if dx:
                hmp("mouse_move %d 0" % dx, 0.05)
            if dy:
                hmp("mouse_move 0 %d" % dy, 0.05)
            return (x, y)

        def click(x, y, cur):
            move_to(x, y, cur)
            hmp("mouse_button 1", 0.12)
            hmp("mouse_button 0", 0.12)
            return (x, y)

        cur = (0, 0)
        # Wait until the compositor has actually painted the desktop: the
        # boot console's caption has to be in the frame before any click
        # means anything.
        painted = False
        for _ in range(20):
            shot = dump("boot")
            if px(shot, CONSOLE_TITLE) == NAVY:
                painted = True
                break
        if not painted:
            print("FAIL: the desktop was never painted (no console caption)")
            return 2

        # 1. Start button (x 2..72, taskbar y 570..600) opens the panel.
        cur = click(35, 585, cur)
        shot = dump("menu")
        if px(shot, PANEL_HEAD) != NAVY:
            print("FAIL: Start painted no panel caption (got %r)" % px(shot, PANEL_HEAD))
            return 2
        if px(shot, PANEL_BODY) != FACE:
            print("FAIL: Start menu body is not the 98 face grey (got %r)"
                  % px(shot, PANEL_BODY))
            return 2

        # 2. Run... row (442..476) opens the modal dialog.
        cur = click(*RUN_ROW, cur=cur)
        baseline = px(shot, DIALOG_TITLE)
        shot = dump("dialog")
        if px(shot, DIALOG_TITLE) != NAVY:
            print("FAIL: no Run dialog caption (got %r)" % px(shot, DIALOG_TITLE))
            return 2
        if px(shot, DIALOG_FIELD) != WHITE:
            print("FAIL: Run dialog edit field is not a white page")
            return 2

        # 3. Typing goes to the dialog and NOT to the console.
        drained = len(buf)
        for ch in "explorer":
            hmp("sendkey %s" % ch, 0.12)
        time.sleep(0.5)
        drain_serial()
        typed = buf[drained:]
        if b"explorer" in typed:
            print("FAIL: the typed command leaked onto the serial console (not modal)")
            return 2
        shot = dump("typed")
        if px(shot, DIALOG_FIELD) != WHITE:
            print("FAIL: the edit field never changed (no local text/painter)")
            return 2
        # Ink past the field's left inset proves characters were accepted.
        ink = any(px(shot, (260 + i * 4, 283)) != WHITE for i in range(6))
        if not ink:
            print("FAIL: typed characters were not painted in the field")
            return 2

        # 4. Enter runs it: the dialog closes and My Computer opens.
        hmp("sendkey ret", 0.2)
        time.sleep(1.2)
        shot = dump("result")
        if px(shot, EXPLORER_TITLE) != NAVY:
            print("FAIL: My Computer did not open (no caption at %r)" % (EXPLORER_TITLE,))
            return 2
        if px(shot, DIALOG_TITLE) == NAVY:
            print("FAIL: the Run dialog stayed on screen after Enter")
            return 2
        # The dialog's caption rect must show the desktop again. What was
        # there before it opened is whatever layer the dialog covered (the
        # console's page here), so compare against that baseline instead of
        # assuming one colour.
        if px(shot, DIALOG_TITLE) != baseline:
            print("FAIL: the dialog left pixels behind (got %r, wanted %r)"
                  % (px(shot, DIALOG_TITLE), baseline))
            return 2

        # 5. Alt+F4 closes the active window (a display-server shortcut that
        # must be swallowed here, not forwarded to the shell).
        hmp("sendkey alt-f4", 0.2)
        time.sleep(1.0)
        shot = dump("closed")
        if px(shot, EXPLORER_TITLE) == NAVY:
            print("FAIL: Alt+F4 did not close My Computer")
            return 2

        # 6. A name that is not a GUI app is typed at the prompt, which is the
        # whole point of the fallback: the shell runs it and prints its output.
        cur = click(35, 585, cur)
        cur = click(*RUN_ROW, cur=cur)
        for ch in "ls":
            hmp("sendkey %s" % ch, 0.12)
        hmp("sendkey ret", 0.2)
        time.sleep(2.0)
        drain_serial()
        if b"readme.txt" not in buf:
            print("FAIL: a non-app command typed in Run never reached the shell")
            return 2
        # 7. Reopen My Computer through Run and exercise focus + keyboard
        # navigation: the caption shows FOCUS, arrows move the selection while
        # the window owns the keyboard, and a click on the desktop hands the
        # keyboard back (caption turns grey) without closing anything.
        cur = click(35, 585, cur)
        cur = click(*RUN_ROW, cur=cur)
        for ch in "explorer":
            hmp("sendkey %s" % ch, 0.12)
        hmp("sendkey ret", 0.2)
        time.sleep(1.2)
        shot = dump("focused")
        if px(shot, EXPLORER_TITLE) != NAVY:
            print("FAIL: the window opened without taking focus")
            return 2
        hmp("sendkey down", 0.15)
        hmp("sendkey down", 0.15)
        time.sleep(0.8)
        shot = dump("nav")
        if px(shot, EXPLORER_ROW1) != NAVY:
            print("FAIL: Down did not move the list selection (got %r)"
                  % px(shot, EXPLORER_ROW1))
            return 2
        hmp("sendkey ret", 0.2)  # open the selected folder
        time.sleep(1.0)
        shot = dump("opened")
        if px(shot, EXPLORER_ROW1) == NAVY:
            print("FAIL: Enter left the old row selected after opening")
            return 2
        cur = click(700, 480, cur)  # the desktop, below the window
        time.sleep(0.8)
        shot = dump("unfocused")
        if px(shot, EXPLORER_TITLE) != GREY:
            print("FAIL: a desktop click did not clear focus (caption %r)"
                  % px(shot, EXPLORER_TITLE))
            return 2
        cur = click(400, 200, cur)  # back inside the window
        time.sleep(0.8)
        shot = dump("refocused")
        if px(shot, EXPLORER_TITLE) != NAVY:
            print("FAIL: clicking the window did not take focus back")
            return 2
        print("PASS: Run dialog is modal, paints, launches My Computer,\n"
              "      Alt+F4 closes it, other names run in the shell, and\n"
              "      focus follows the click with keyboard navigation")
        if not args.keep:
            for n in ("menu", "dialog", "typed", "result"):
                try:
                    os.unlink("/tmp/v2_run_%s.ppm" % n)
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
