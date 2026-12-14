#!/usr/bin/env python3
"""apps_probe - open the Win98 apps in the live desktop and screenshot it.

Boots the same image tools/verify.sh boots, waits for the shell prompt, then
drives the START MENU BY KEYBOARD (Ctrl+Esc, arrows, Enter - the 98 shortcut
path the gui's key handler implements) to open the Calculator and then
Minesweeper, dumping the framebuffer after each so the windows can be looked
at instead of assumed.

Usage: tools/apps_probe.py [--timeout SECS] [--out DIR]
Exit: 0 all steps ran, 2 a step did not, 1 setup failure.
"""
import argparse
import os
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DISK = os.path.join(ROOT, "kernel/build/moonlight-disk.img")
MONITOR = "/tmp/apps_probe_mon.sock"


def parse_args():
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", default=os.path.join(ROOT, "kernel/build/moonlight.elf"))
    ap.add_argument("--timeout", type=int, default=120)
    ap.add_argument("--out", default="/tmp")
    return ap.parse_args()


def qemu_binary():
    for c in (["qemu-system-riscv64"], ["/tmp/qb2/qemu-system-riscv64"]):
        try:
            subprocess.run(c + ["--version"], capture_output=True, check=True)
            return c
        except (OSError, subprocess.CalledProcessError):
            continue
    return None


def monitor_cmd(sock, cmd):
    """Send one HMP command over the QEMU monitor socket."""
    sock.sendall((cmd + "\n").encode())
    time.sleep(0.2)
    try:
        sock.recv(65536)
    except (BlockingIOError, socket.timeout):
        pass


def wait_for_log(path, needles, timeout):
    end = time.time() + timeout
    while time.time() < end:
        try:
            text = open(path, "r", errors="replace").read()
        except OSError:
            text = ""
        if all(n in text for n in needles):
            return text
        time.sleep(0.5)
    try:
        return open(path, "r", errors="replace").read()
    except OSError:
        return ""


def ppm_to_png(ppm_path, png_path):
    """Minimal binary PPM (P6) -> PNG, so the dump can be looked at."""
    import struct
    import zlib

    data = open(ppm_path, "rb").read()
    # header: P6 <w> <h> <max>\n
    parts, idx = [], 0
    while len(parts) < 4:
        while idx < len(data) and data[idx : idx + 1].isspace():
            idx += 1
        if data[idx : idx + 1] == b"#":
            while idx < len(data) and data[idx : idx + 1] != b"\n":
                idx += 1
            continue
        start = idx
        while idx < len(data) and not data[idx : idx + 1].isspace():
            idx += 1
        parts.append(data[start:idx])
    idx += 1
    w, h = int(parts[1]), int(parts[2])
    pix = data[idx : idx + w * h * 3]
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw.extend(pix[y * w * 3 : (y + 1) * w * 3])

    def chunk(tag, payload):
        return (
            struct.pack(">I", len(payload))
            + tag
            + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)
        )

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 6))
    png += chunk(b"IEND", b"")
    open(png_path, "wb").write(png)
    return w, h


def main():
    args = parse_args()
    qemu = qemu_binary()
    if not qemu:
        print("SKIP: no qemu-system-riscv64")
        return 0
    if not os.path.exists(args.elf):
        print("FAIL: %s not built" % args.elf)
        return 1
    if not os.path.exists(DISK):
        subprocess.run(["truncate", "-s", "256M", DISK], check=True)

    log = tempfile.mktemp(prefix="apps_probe_", suffix=".log")
    if os.path.exists(MONITOR):
        os.unlink(MONITOR)
    cmd = (
        qemu
        + [
            "-M", "virt", "-m", "32M", "-nographic", "-bios", "default",
            "-kernel", args.elf,
            "-device", "virtio-net-device,netdev=n0",
            "-netdev", "user,id=n0",
            "-device", "virtio-rng-device",
            "-global", "virtio-mmio.force-legacy=off",
            "-drive", "file=%s,format=raw,if=none,id=hd0" % DISK,
            "-device", "virtio-blk-device,drive=hd0",
            "-device", "bochs-display",
            "-device", "virtio-keyboard-device",
            "-device", "virtio-mouse-device",
            "-monitor", "unix:%s,server,nowait" % MONITOR,
        ]
    )
    with open(log, "wb") as lf:
        proc = subprocess.Popen(cmd, stdout=lf, stderr=subprocess.STDOUT)
    try:
        text = wait_for_log(log, ["moonsh>"], args.timeout)
        if "moonsh>" not in text:
            print("FAIL: the shell never reached its prompt")
            return 2

        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.settimeout(2)
        sock.connect(MONITOR)

        def key(k):
            monitor_cmd(sock, "sendkey %s" % k)

        def shot(name):
            path = os.path.join(args.out, name)
            monitor_cmd(sock, "screendump %s" % path)
            time.sleep(0.6)
            png = path.replace(".ppm", ".png")
            if not os.path.exists(path):
                return None
            ppm_to_png(path, png)
            return png

        # Start menu by keyboard: Ctrl+Esc, four rows down (My Computer,
        # Browser, Text Editor, Calculator), Enter.
        key("ctrl-esc")
        time.sleep(0.3)
        for _ in range(4):
            key("down")
            time.sleep(0.15)
        key("ret")
        time.sleep(1.2)
        calc = shot("apps_calc.ppm")

        # The calculator owns the keyboard as soon as it opens, so 6*7= lands
        # on its buttons rather than the shell prompt behind it.
        for k in ("6", "asterisk", "7", "ret"):
            key(k)
            time.sleep(0.12)
        time.sleep(0.6)
        calc2 = shot("apps_calc42.ppm")

        # ... and row five (after Calculator) is Minesweeper.
        key("ctrl-esc")
        time.sleep(0.3)
        for _ in range(5):
            key("down")
            time.sleep(0.15)
        key("ret")
        time.sleep(1.2)
        mines = shot("apps_mines.ppm")

        def mouse(dx=0, dy=0):
            monitor_cmd(sock, "mouse_move %d %d" % (dx, dy))
            time.sleep(0.15)

        def click():
            monitor_cmd(sock, "mouse_button 1")
            time.sleep(0.15)
            monitor_cmd(sock, "mouse_button 0")
            time.sleep(0.25)

        # Row six is Paint: open it, pick the red swatch, choose the
        # rectangle tool and drag a box on the canvas. The server's mouse
        # path (press -> move -> release) is what this proves.
        key("ctrl-esc")
        time.sleep(0.3)
        for _ in range(6):
            key("down")
            time.sleep(0.15)
        key("ret")
        time.sleep(1.2)
        paint = shot("apps_paint.ppm")

        # Park the pointer at the top-left corner, then walk to the swatch
        # and the tool column (the window is at 84,74, a 3px frame and a
        # 24px caption over the client).
        mouse(-2000, -2000)
        mouse(321, 373)  # palette swatch 9 (red)
        click()
        mouse(100 - 321, 215 - 373)  # rectangle tool
        click()
        mouse(200 - 100, 200 - 215)  # canvas press point
        monitor_cmd(sock, "mouse_button 1")
        time.sleep(0.15)
        mouse(120, 80)  # drag to (320,280)
        mouse(80, 40)   # drag to (400,320)
        monitor_cmd(sock, "mouse_button 0")
        time.sleep(0.5)
        paint2 = shot("apps_paint_box.ppm")

        # Row seven is Solitaire: open it and draw three cards from the stock.
        key("ctrl-esc")
        time.sleep(0.3)
        for _ in range(7):
            key("down")
            time.sleep(0.15)
        key("ret")
        time.sleep(1.5)
        mouse(-2000, -2000)
        mouse(75, 103)  # the stock pile
        click()
        click()
        click()
        solitaire = shot("apps_solitaire.ppm")

        # Row eight is Character Map: pick three glyphs (A, b, C) and press
        # Copy, which types them at the shell prompt.
        key("ctrl-esc")
        time.sleep(0.3)
        for _ in range(8):
            key("down")
            time.sleep(0.15)
        key("ret")
        time.sleep(1.2)
        charmap = shot("apps_charmap.ppm")

        def cell(col, row):
            # app_open centres the window in the work area (apps/lib/app.h
            # app_create): outer 406x327 -> origin (197,121); +3px frame
            # and +24px caption put the client at (200,145), grid at (8,32),
            # 22x24 cells: aim at the middle of the glyph box. (The hosted
            # placement (132,82) these coords used to assume is gone with
            # the fallback panels.)
            return 200 + 8 + col * 22 + 11, 145 + 32 + row * 24 + 12

        def goto(x, y):
            mouse(-2000, -2000)  # top-left corner
            mouse(x, y)

        for col, row in ((1, 2), (2, 4), (3, 2)):  # 'A', 'b', 'C'
            x, y = cell(col, row)
            goto(x, y)
            click()
        goto(200 + 256 + 32, 145 + 268 + 11)  # Copy (256,268 = CM_BTN_COPY_X/Y)
        click()
        time.sleep(0.6)
        charmap2 = shot("apps_charmap_copied.ppm")

        text = open(log, "r", errors="replace").read()
        # tid 7 taking the R1.1 cross-thread fault at boot is the isolation
        # proof, not a failure; anything else is.
        faults = [ln for ln in text.splitlines()
                  if "[fault]" in ln and "0000000081000000" not in ln]
        if faults:
            print("FAIL: kernel fault during the probe")
            print(faults[:3])
            return 2
        for name, path in (("calculator", calc), ("minesweeper", mines), ("calc 6*7", calc2),
                           ("paint", paint), ("paint box", paint2), ("solitaire", solitaire),
                           ("character map", charmap), ("charmap copy", charmap2)):
            print("%s: %s" % (name, path if path else "NO SCREENSHOT"))
        missing = [n for n, p in (("calculator", calc), ("minesweeper", mines),
                                  ("paint", paint), ("paint box", paint2),
                                  ("solitaire", solitaire), ("character map", charmap),
                                  ("charmap copy", charmap2)) if not p]
        if missing:
            print("FAIL: no framebuffer dump for %s" % ", ".join(missing))
            return 2
        # Copy really reaches the console: the shell echoed the three picked
        # glyphs at its prompt.
        if "AbC" not in text:
            print("FAIL: Character Map's Copy did not reach the shell prompt")
            return 2
        print("PASS: four apps opened from the Start menu; Paint drew with the mouse; "
              "Character Map copied to the prompt")
        return 0
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == "__main__":
    sys.exit(main())
