#!/usr/bin/env python3
"""GUI smoke: proves the double-buffered compositor actually flips.

Boots the image with a bochs display and no window (`-display none`), drives the
shell over a serial socket, and captures the framebuffer with the QEMU monitor
`screendump` command before and after typing a command.

The two captures must DIFFER: the composer paints the back frame and shows it
with a VBE Y_OFFSET flip, so if the device ignored the panning registers the
screen would stay frozen on the first frame and the second capture would be
byte-identical. A blank or single-colour first capture fails too (the desktop is
painted before the prompt).

Usage: tools/gui_smoke.py [--keep]
Exit: 0 pass, 2 fail, 1 setup failure.
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 800, 600
SER = "/tmp/v2_gui_ser.sock"
MON = "/tmp/v2_gui_mon.sock"


def read_ppm(path):
    with open(path, "rb") as fh:
        data = fh.read()
    if not data.startswith(b"P6"):
        raise SystemExit("%s is not a binary PPM (device did not dump?)" % path)
    # "P6\n<w> <h>\n255\n" + binary pixels (QEMU's screendump layout).
    parts = data.split(b"\n", 3)
    if len(parts) < 4 or parts[0].strip() != b"P6":
        raise SystemExit("malformed PPM: %s" % path)
    dims = [int(x) for x in parts[1].split()]
    if dims != [W, H]:
        raise SystemExit("unexpected framebuffer size %s" % (dims,))
    return parts[3]


def is_blank(pix):
    # A painted desktop has many distinct colours; a blank frame has one.
    return len(set(pix[i:i + 3] for i in range(0, min(len(pix), W * H * 3), 3 * 997))) <= 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", default=os.path.join(ROOT, "kernel/build/moonlight.elf"))
    ap.add_argument("--disk", default=os.path.join(ROOT, "kernel/build/moonlight-disk.img"))
    ap.add_argument("--timeout", type=int, default=120)
    args = ap.parse_args()

    qemu = subprocess.run(["bash", "-lc", "command -v qemu-system-riscv64"],
                          capture_output=True, text=True).stdout.strip()
    if not qemu:
        sys.exit("qemu-system-riscv64 not found")
    for p in (SER, MON):
        if os.path.exists(p):
            os.unlink(p)

    # A socket serial port keeps the shell readable AND writable without a
    # window: -display none still enumerates the bochs device on ECAM.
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
        # Serial console.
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
        ser.settimeout(0.5)
        buf = b""
        while time.time() < deadline and b"SHELL: moonsh prompt up" not in buf:
            try:
                chunk = ser.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                break
            buf += chunk
        if b"SHELL: moonsh prompt up" not in buf:
            print("FAIL: shell prompt never came up")
            return 1

        mon = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        mon.connect(MON)
        mon.settimeout(0.5)

        def dump(path):
            mon.sendall(("screendump %s\n" % path).encode())
            time.sleep(0.6)
            try:
                mon.recv(65536)
            except socket.timeout:
                pass

        time.sleep(0.8)
        dump("/tmp/shot1.ppm")
        ser.sendall(b"ls\n")
        time.sleep(1.2)          # one composite per wake, both flips
        dump("/tmp/shot2.ppm")

        a = read_ppm("/tmp/shot1.ppm")
        b = read_ppm("/tmp/shot2.ppm")
        if is_blank(a):
            print("FAIL: first framebuffer capture is blank (desktop never painted)")
            return 2
        if a == b:
            print("FAIL: the frame did not change after a command "
                  "(VBE panning flip is not taking effect)")
            return 2
        # The bottom strip is the taskbar band: it must be painted, not black.
        row = (H - 4) * W * 3
        band = set(a[row + i:row + i + 3] for i in range(0, W * 3, 3 * 53))
        if len(band) < 2:
            print("FAIL: taskbar band is a single colour (%d)" % len(band))
            return 2

        # Pointer trail: the sprite used to save-under itself straight into the
        # scanout buffer, so after a flip its saved pixels came from the OTHER
        # frame and moving the mouse dragged stale desktop around. Sweep the
        # pointer across an empty piece of desktop in small steps and require
        # that the swept pixels are byte-identical to the pre-sweep capture -
        # a leftover arrow would be. (The old check demanded bare WIN98 teal;
        # the moon wallpaper has covered this patch since long before this
        # probe was last green, which A/B against the pre-fallback kernel
        # proved. The invariant that catches a trail is "unchanged", not a
        # particular colour.)
        def hmp(cmd, settle=0.05):
            mon.sendall((cmd + "\n").encode())
            time.sleep(settle)
            try:
                mon.recv(65536)
            except socket.timeout:
                pass

        hmp("mouse_move -2000 -2000")
        hmp("mouse_move -2000 -2000")
        hmp("mouse_move 600 0")
        hmp("mouse_move 0 455")
        for _ in range(16):
            hmp("mouse_move 8 0")
        time.sleep(0.8)
        dump("/tmp/shot3.ppm")
        c = read_ppm("/tmp/shot3.ppm")
        trail = 0
        for y in range(455, 520):  # the sprite is 16px tall below the path
            # Stops short of the FINAL sprite (x 728..744): the live pointer is
            # not a trail, everything before it must be the desktop again.
            for x in range(600, 724):
                i = (y * W + x) * 3
                if c[i:i + 3] != b[i:i + 3]:
                    trail += 1
        if trail:
            print("FAIL: %d pointer-trail pixels left on the desktop" % trail)
            return 2
        print("PASS: desktop painted, the flip advanced, no pointer trail")
        return 0
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == "__main__":
    sys.exit(main())
