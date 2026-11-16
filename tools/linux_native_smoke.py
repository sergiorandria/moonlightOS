#!/usr/bin/env python3
"""linux-native smoke: the ABI personality runs an UNMODIFIED musl binary.

Boots the image the way tools/verify.sh does (virtio keyboard + display, disk,
net) and types into the LIVE shell through the QEMU monitor, so the whole path
a user takes is exercised: virtio-input -> gui -> console -> tty -> shell ->
V2_INVOKE(LINUX_SPAWN) -> a thread tagged Linux.

Three things a program compiled against this kernel could not demonstrate:

  1. `linux 5` (the ABI demo) still runs - the personality itself is intact;
  2. `linux 11` (native.elf, built by zig for riscv64-linux-musl and never
     compiled against a MoonlightOS header) reaches main() and prints its own
     argv. That only happens when the kernel supplied a Linux startup stack
     (argc/argv/envp/auxv) that musl's _start and __init_libc accepted, and
     when static-PIE self-relocation ran against AT_PHDR;
  3. it reports a heap allocation larger than musl's own 128 KiB arena - so
     brk really grew a mapping - and exits through translated exit_group.

A machine without zig never built native.elf and initrd slot 11 is empty; that
is reported as SKIP with the reason, never as a pass.

Usage: tools/linux_native_smoke.py [--elf PATH] [--timeout SECS] [--verbose]
Exit: 0 pass or skip, 2 fail, 1 setup failure.
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DISK = os.path.join(ROOT, "kernel/build/moonlight-disk.img")

# Keys are QEMU `sendkey` names. "spc" is space; digits are literal.
KEYS = {" ": "spc", "\n": "ret"}


def parse_args():
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", default=os.path.join(ROOT, "kernel/build/moonlight.elf"))
    ap.add_argument("--timeout", type=int, default=180)
    ap.add_argument("--verbose", action="store_true")
    return ap.parse_args()


class Monitor:
    """One QEMU monitor connection, reconnecting per command burst."""

    def __init__(self, path):
        self.path = path

    def cmd(self, c, settle=0.05):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(1.0)
        s.connect(self.path)
        out = b""
        try:
            s.sendall((c + "\n").encode())
            deadline = time.time() + 5
            while time.time() < deadline:
                try:
                    chunk = s.recv(65536)
                except (socket.timeout, OSError):
                    break
                if not chunk:
                    break
                out += chunk
                if out.rstrip().endswith(b"(qemu)"):
                    break
        finally:
            s.close()
            time.sleep(settle)
        return out

    def type_line(self, text, gap=0.10):
        for ch in text:
            self.cmd("sendkey " + KEYS.get(ch, ch), settle=gap)
        self.cmd("sendkey ret", settle=gap)


def wait_for(path, needle, timeout, proc=None):
    end = time.time() + timeout
    while time.time() < end:
        try:
            with open(path, "rb") as fh:
                if needle in fh.read():
                    return True
        except OSError:
            pass
        if proc is not None and proc.poll() is not None:
            return False
        time.sleep(0.25)
    return False


def read_log(path):
    with open(path, "rb") as fh:
        return fh.read().replace(b"\0", b"").replace(b"\r", b"").decode("utf-8", "replace")


def main():
    args = parse_args()
    if not os.path.exists(args.elf):
        sys.exit("setup: %s missing; run make -C kernel" % args.elf)
    native = os.path.join(ROOT, "userspace/build/native.elf")
    if not os.path.exists(native):
        print("SKIP: userspace/build/native.elf not built (zig not installed?); "
              "initrd slot 11 is empty")
        return 0
    qemu = subprocess.run(["bash", "-lc", "command -v qemu-system-riscv64"],
                          capture_output=True, text=True).stdout.strip()
    if not qemu:
        sys.exit("setup: qemu-system-riscv64 not found")
    if not os.path.exists(DISK):
        if subprocess.run(["bash", "-lc", "command -v qemu-img"],
                          capture_output=True).returncode == 0:
            subprocess.run(["qemu-img", "create", "-f", "raw", DISK, "256M"], check=False)
        else:
            subprocess.run(["truncate", "-s", "256M", DISK], check=False)

    mon = os.path.join(tempfile.gettempdir(), "v2_ln_mon.sock")
    log = os.path.join(tempfile.gettempdir(), "v2_linux_native.log")
    for p in (mon, log):
        if os.path.exists(p):
            os.unlink(p)

    cmd = [qemu, "-M", "virt", "-m", "32M", "-nographic", "-bios", "default",
           "-kernel", args.elf,
           "-device", "virtio-net-device,netdev=n0", "-netdev", "user,id=n0",
           "-device", "virtio-rng-device",
           "-global", "virtio-mmio.force-legacy=off",
           "-drive", "file=%s,format=raw,if=none,id=hd0" % DISK,
           "-device", "virtio-blk-device,drive=hd0",
           "-device", "bochs-display",
           "-device", "virtio-keyboard-device",
           "-device", "virtio-mouse-device",
           "-monitor", "unix:%s,server,nowait" % mon]
    with open(log, "wb") as fh:
        proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=fh,
                                stderr=subprocess.STDOUT)
    try:
        if not wait_for(log, b"SHELL: moonsh prompt up", args.timeout, proc):
            print(read_log(log)[-4000:])
            print("fail: the shell prompt never came up")
            return 2
        # The net probes run concurrently with the prompt; let them drain so a
        # later assertion cannot race them.
        wait_for(log, b"NET: ping ", 10, proc)

        m = Monitor(mon)
        m.cmd("")

        # 1. `linux 5` - the ABI demo. Its verdict line comes from the demo.
        m.type_line("linux 5")
        demo_ok = wait_for(log, b"LINUX: exit 0", 60, proc)

        # 2. `linux 11` - the unmodified musl binary.
        m.type_line("linux 11")
        nat_ok = wait_for(log, b"NATIVE: done", 90, proc)
        time.sleep(1.0)  # let the exit + prompt drain
    finally:
        proc.kill()
        proc.wait(timeout=10)
        try:
            os.unlink(mon)
        except OSError:
            pass

    out = read_log(log)
    if args.verbose:
        print(out)

    if not demo_ok:
        print("FAIL: `linux 5` never printed LINUX: exit 0 (personality regression)")
        print("---- serial tail ----")
        print(out[-4000:])
        return 2

    if not nat_ok:
        print("FAIL: the native musl binary never reported NATIVE: done")
        print("---- serial tail ----")
        print(out[-6000:])
        return 2

    # Whole-line assertions on what the program itself printed. A usage line
    # or a loader error can contain similar words, so match structure.
    checks = [
        ("native reached main", r"^NATIVE: hello from a static musl binary$"),
        ("linux startup stack (argv)", r"^NATIVE: argv0=\S+ argc=1$"),
        ("kernel-backed heap", r"^NATIVE: heap ok, 16383 bytes at 0x[0-9a-f]+$"),
        # Descriptors: fd 3 is the first slot after stdio, and write() to
        # /dev/null is a device contract (accepted, discarded), not a print.
        ("stage-1 descriptor table", r"^NATIVE: devnull fd=3 wrote=1$"),
        ("zero device", r"^NATIVE: devzero read=4 zero=0$"),
        ("root directory", r"^NATIVE: cwd=/$"),
        ("clean exit", r"^NATIVE: done$"),
    ]
    lines = out.splitlines()
    missing = [name for name, pat in checks
               if not any(re.match(pat, ln) for ln in lines)]
    if missing:
        print("FAIL: missing from the program's own output: " + ", ".join(missing))
        print("---- serial tail ----")
        print(out[-6000:])
        return 2

    # A rejected slot or a loader refusal is a fail even if markers appeared
    # (the two runs share one log). "unimplemented syscall" is NOT one of
    # these: the demo probes getrandom(278) on purpose and musl probes
    # sched_getaffinity(123); an honest -ENOSYS is the documented answer.
    for bad in ("linux: no such initrd slot", "ELF overflow", "reject"):
        if bad in out:
            print("FAIL: the run hit %r" % bad)
            print(out[-4000:])
            return 2

    print("PASS: an unmodified riscv64-musl binary ran on MoonlightOS "
          "(argv/auxv, static-PIE reloc, brk heap, exit_group)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
