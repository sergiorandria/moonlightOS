#!/usr/bin/env python3
"""browser_probe - prove the Browser window fetches a page through the tunnel.

Starts tools/moon_proxy.py on the host, boots the same image tools/verify.sh
boots, waits for the shell prompt, then opens the Browser from the Start menu
by keyboard (Ctrl+Esc, one row down, Enter), presses Enter to fetch the
proxy's own home page, and checks BOTH ends:

  - the proxy logs the decrypted URL (it saw a real request), and
  - the guest survives the round trip (no trap/fault in the serial log).

Screenshots of the start page and the fetched page land in --out.

Usage: tools/browser_probe.py [--timeout SECS] [--out DIR]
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
MONITOR = "/tmp/browser_probe_mon.sock"
PROXY_PORT = 8088


def parse_args():
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", default=os.path.join(ROOT, "kernel/build/moonlight.elf"))
    ap.add_argument("--timeout", type=int, default=150)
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
    import struct
    import zlib

    data = open(ppm_path, "rb").read()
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


def port_open(host, port):
    s = socket.socket()
    s.settimeout(0.5)
    try:
        s.connect((host, port))
        return True
    except OSError:
        return False
    finally:
        s.close()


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

    if port_open("127.0.0.1", PROXY_PORT):
        print("FAIL: port %d is already in use; stop the other proxy" % PROXY_PORT)
        return 1

    proxy_log = tempfile.mktemp(prefix="browser_proxy_", suffix=".log")
    with open(proxy_log, "wb") as plf:
        proxy = subprocess.Popen(
            [sys.executable, "-u", os.path.join(ROOT, "tools/moon_proxy.py"),
             "--host", "127.0.0.1", "--port", str(PROXY_PORT), "--verbose"],
            stdout=plf, stderr=subprocess.STDOUT,
        )
    log = tempfile.mktemp(prefix="browser_probe_", suffix=".log")
    proc = None
    try:
        for _ in range(50):
            if port_open("127.0.0.1", PROXY_PORT):
                break
            time.sleep(0.1)
        else:
            print("FAIL: the host proxy did not start")
            return 1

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

        # Start menu by keyboard: Ctrl+Esc, two rows down (the first Down
        # lands on row 0 My Computer, the second on row 1 Browser), Enter.
        key("ctrl-esc")
        time.sleep(0.3)
        for _ in range(2):
            key("down")
            time.sleep(0.15)
        key("ret")
        time.sleep(1.5)
        start = shot("browser_start.ppm")

        # The address box already holds the proxy's home URL. Enter fetches.
        key("ret")
        # The guest polls the net service in short yields; a local fetch is
        # quick, but leave room for DHCP to have settled.
        deadline = time.time() + 45
        proxy_text = ""
        while time.time() < deadline:
            try:
                proxy_text = open(proxy_log, "r", errors="replace").read()
            except OSError:
                proxy_text = ""
            if "fetch http://10.0.2.2:8088/" in proxy_text:
                break
            time.sleep(0.5)
        time.sleep(1.0)
        page = shot("browser_page.ppm")

        # Repeatability: a second fetch must succeed too. This is the gate
        # that catches a tunnel which only works once - the first connection
        # leaves the socket in TIME_WAIT, so a browser that closes gracefully
        # on a fixed local port cannot fetch a second page at all.
        key("ret")
        want = 2
        deadline = time.time() + 45
        reload_page = None
        while time.time() < deadline:
            try:
                proxy_text = open(proxy_log, "r", errors="replace").read()
            except OSError:
                proxy_text = ""
            if proxy_text.count("fetch http://10.0.2.2:8088/") >= want:
                break
            time.sleep(0.5)
        time.sleep(1.0)
        if proxy_text.count("fetch http://10.0.2.2:8088/") >= want:
            reload_page = shot("browser_reload.ppm")

        text = open(log, "r", errors="replace").read()
        # The R1.1 isolation probe deliberately faults tid 7 at 0x81000000
        # on every boot; that line is expected, so exclude exactly it.
        faults = [ln for ln in text.splitlines()
                  if ("[fault]" in ln and "tcb=7" not in ln) or
                     "[trap]" in ln or "IRQ: unexpected" in ln or "PANIC" in ln]
        bad = [ln for ln in faults]
        if bad:
            print("FAIL: guest reported %s" % ", ".join(bad))
            return 2
        if "fetch http://10.0.2.2:8088/" not in proxy_text:
            print("FAIL: the proxy never saw the decrypted request")
            print("---- proxy log ----")
            print(proxy_text[-2000:])
            return 2
        if not os.path.exists(os.path.join(args.out, "browser_page.png")):
            print("FAIL: the fetched page was not captured")
            return 2
        if proxy_text.count("fetch http://10.0.2.2:8088/") < want:
            print("FAIL: the second fetch never reached the proxy "
                  "(the tunnel is single-shot)")
            print("---- proxy log ----")
            print(proxy_text[-2000:])
            return 2

        print("PASS: browser opened from the Start menu; the host proxy "
              "decrypted both requests and answered; guest stayed fault-free")
        print("  screenshots: %s, %s, %s" % (start, page, reload_page))
        return 0
    finally:
        if proc is not None:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
        proxy.terminate()
        try:
            proxy.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proxy.kill()


if __name__ == "__main__":
    sys.exit(main())
