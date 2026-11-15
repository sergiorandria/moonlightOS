#!/usr/bin/env python3
"""qemu-probe.py - template for an end-to-end desktop/kernel probe.

Skeleton only: QEMU machine, devices and key names vary per project. Edit the
BASE_ARGS and the action sequence, keep the structure:

  1. boot to a conditional readiness marker (timeout, fail closed);
  2. drive real input through the human monitor;
  3. capture a screenshot / read serial state;
  4. fail on kernel faults;
  5. always kill the guest.

Usage:
  python3 qemu-probe.py --kernel build/kernel.elf \
      --marker "desktop ready" \
      --key ctrl-esc --key down --key ret \
      --screenshot /tmp/probe.ppm

Standard library only. Exit 0 only on PASS.
"""
import argparse
import os
import select
import socket
import subprocess
import sys
import tempfile
import time

BASE_ARGS = ["-M", "virt", "-m", "32M", "-nographic", "-bios", "default"]


def wait_for_marker(log_path, marker, timeout):
    """Poll the serial log until `marker` appears. Returns (text, ok)."""
    deadline = time.time() + timeout
    text = ""
    while time.time() < deadline:
        if os.path.exists(log_path):
            with open(log_path, "r", errors="replace") as f:
                text = f.read()
            if marker in text:
                return text, True
        time.sleep(0.1)
    return text, False


def connect_monitor(path, timeout):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            sock.settimeout(2.0)
            sock.connect(path)
            return sock
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("monitor socket did not accept: %s" % path)


def mon(sock, line, settle=0.05):
    """Send one human-monitor command and drain its reply."""
    sock.sendall((line + "\n").encode())
    end = time.time() + settle
    out = b""
    while time.time() < end:
        r, _, _ = select.select([sock], [], [], 0.02)
        if not r:
            continue
        try:
            chunk = sock.recv(65536)
        except OSError:
            break
        if not chunk:
            break
        out += chunk
    return out.decode(errors="replace")


def sendkey(sock, key):
    mon(sock, "sendkey %s" % key, settle=0.12)


def key_sequence(sock, keys, delay=0.15):
    for key in keys:
        sendkey(sock, key)
        time.sleep(delay)


def screenshot(sock, path):
    try:
        os.unlink(path)
    except FileNotFoundError:
        pass
    mon(sock, "screendump %s" % path, settle=0.8)
    for _ in range(40):
        if os.path.exists(path) and os.path.getsize(path) > 0:
            return True
        time.sleep(0.1)
    return False


def faults_in(text, allow):
    bad = []
    for line in text.splitlines():
        if "[fault]" not in line and "PANIC" not in line:
            continue
        if any(a and a in line for a in allow):
            continue
        bad.append(line)
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-riscv64"))
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--marker", default="desktop ready")
    ap.add_argument("--key", action="append", default=[], help="monitor key name (repeatable)")
    ap.add_argument("--screenshot", help="PPM output path")
    ap.add_argument("--extra", action="append", default=[], help="extra QEMU args (repeatable)")
    ap.add_argument("--allow-fault", action="append", default=[],
                    help="substring of an expected/injected fault line")
    ap.add_argument("--timeout", type=float, default=120.0)
    args = ap.parse_args()

    if not os.path.exists(args.kernel):
        print("FAIL: kernel not found: %s" % args.kernel)
        return 2

    log_path = tempfile.mktemp(prefix="qemu_probe_", suffix=".log")
    mon_path = "/tmp/qemu_probe_%d.sock" % os.getpid()
    try:
        os.unlink(mon_path)
    except FileNotFoundError:
        pass

    cmd = [args.qemu] + BASE_ARGS + [
        "-kernel", args.kernel,
        "-monitor", "unix:%s,server,nowait" % mon_path,
    ] + args.extra

    with open(log_path, "wb") as log:
        proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
    sock = None
    try:
        text, ok = wait_for_marker(log_path, args.marker, args.timeout)
        if not ok:
            print("FAIL: marker %r not seen in %.0fs" % (args.marker, args.timeout))
            print(text[-2000:])
            return 2

        sock = connect_monitor(mon_path, 10.0)
        key_sequence(sock, args.key)

        if args.screenshot and not screenshot(sock, args.screenshot):
            print("FAIL: no screenshot at %s" % args.screenshot)
            return 2

        with open(log_path, "r", errors="replace") as f:
            text = f.read()
        bad = faults_in(text, args.allow_fault)
        if bad:
            print("FAIL: kernel fault during probe")
            for line in bad[:5]:
                print("  " + line)
            return 2

        print("PASS: marker, input and fault checks passed")
        if args.screenshot:
            print("screenshot: %s" % args.screenshot)
        return 0
    finally:
        if sock is not None:
            sock.close()
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        try:
            os.unlink(mon_path)
        except FileNotFoundError:
            pass


if __name__ == "__main__":
    sys.exit(main())
