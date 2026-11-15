#!/usr/bin/env python3
"""HTTP smoke driver: `wget` from the MoonlightOS shell against a real server.

Boots the image under QEMU with user-mode networking (10.0.2.2 is the host),
serves a small file from the host, types `wget ...` into the guest shell over
the serial console, and checks the body arrived on the serial log.

The shell reads the UART under -nographic, so the command goes to QEMU's stdin.
The virtio-keyboard path through the monitor is deliberately not used: it drops
keystroke bursts, which makes it useless for scripted input.

With --persist it also proves the disk path: download into a VFS file, `sync`,
reboot, and `cat` the file back out of the restored filesystem.

Exit status: 0 on success, 2 when the expected marker never arrived, 1 on
setup failure.
"""
import argparse
import http.server
import os
import socketserver
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BODY = "MOONLIGHT-HTTP-OK\nsecond line\n"


def boot(elf, log_path, disk):
    qemu = subprocess.run(["bash", "-lc", "command -v qemu-system-riscv64"],
                          capture_output=True, text=True).stdout.strip()
    if not qemu:
        sys.exit("qemu-system-riscv64 not found")
    # Mirrors tools/verify.sh's smoke line so the same hardware is exercised.
    args = [
        qemu, "-M", "virt", "-m", "32M", "-nographic", "-bios", "default",
        "-kernel", elf,
        "-device", "virtio-net-device,netdev=n0", "-netdev", "user,id=n0",
        "-device", "virtio-rng-device", "-global", "virtio-mmio.force-legacy=off",
        "-drive", "file=%s,format=raw,if=none,id=hd0" % disk,
        "-device", "virtio-blk-device,drive=hd0",
        "-device", "bochs-display", "-device", "virtio-keyboard-device",
        "-device", "virtio-mouse-device",
    ]
    log = open(log_path, "wb")
    proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=log,
                            stderr=subprocess.STDOUT)
    return proc, log


def wait_for(path, needle, timeout):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with open(path, "rb") as fh:
                if needle.encode() in fh.read():
                    return True
        except FileNotFoundError:
            pass
        time.sleep(0.25)
    return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8000)
    ap.add_argument("--elf", default=os.path.join(ROOT, "kernel/build/moonlight.elf"))
    ap.add_argument("--disk", default=os.path.join(ROOT, "kernel/build/moonlight-disk.img"))
    ap.add_argument("--timeout", type=int, default=120)
    ap.add_argument("--persist", action="store_true",
                    help="also verify download -> sync -> reboot -> cat")
    args = ap.parse_args()

    serve_dir = tempfile.mkdtemp()
    with open(os.path.join(serve_dir, "hello.txt"), "w") as fh:
        fh.write(BODY)

    handler = lambda *a, **kw: http.server.SimpleHTTPRequestHandler(
        *a, directory=serve_dir, **kw)
    socketserver.TCPServer.allow_reuse_address = True
    srv = socketserver.TCPServer(("127.0.0.1", args.port), handler)
    threading.Thread(target=srv.serve_forever, daemon=True).start()

    log_path = "/tmp/v2_http.log"

    def run_boot(commands, expect, label, timeout=90):
        """Boot, type one command, wait for its marker. Returns the log path."""
        path = log_path + "." + label.split()[0].replace("/", "_")
        if os.path.exists(path):
            os.unlink(path)
        proc, log = boot(args.elf, path, args.disk)
        try:
            if not wait_for(path, "SHELL: moonsh prompt up", args.timeout):
                print("FAIL: shell prompt never came up (%s)" % label)
                return False
            time.sleep(1.0)
            for cmd in commands:
                # Small chunks: the console/tty input ring drops a whole line
                # written in one burst (the shell then runs a truncated one).
                for i in range(0, len(cmd), 8):
                    proc.stdin.write(cmd[i:i + 8].encode())
                    proc.stdin.flush()
                    time.sleep(0.05)
                proc.stdin.write(b"\n")
                proc.stdin.flush()
                time.sleep(0.5)
            needs = expect if isinstance(expect, (list, tuple)) else [expect]
            for needle in needs:
                if not wait_for(path, needle, timeout):
                    print("FAIL: %s (%s never appeared in %s)" % (label, needle, path))
                    return False
            print("PASS: %s" % label)
            run_boot.last_log = path
            return True
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
            log.close()

    try:
        if not run_boot(["wget 10.0.2.2 %d /hello.txt" % args.port],
                        "MOONLIGHT-HTTP-OK", "wget fetched the body over HTTP"):
            return 2
        if args.persist:
            # Download AND sync in one boot: `sync` commits the RAM VFS, so a
            # separate boot would start from the previously mounted image (the
            # new file would be gone before it could ever be sealed).
            if not run_boot(["wget -o /dl.txt 10.0.2.2 %d /hello.txt" % args.port, "sync"],
                            ["wget: saved", "sync: filesystem committed to disk"],
                            "wget -o stored the body and sync sealed it"):
                return 2
            # Second boot: the fs must come back from the disk, and the file
            # must still hold the body (not the HTTP headers).
            if not run_boot(["cat /dl.txt"], "MOONLIGHT-HTTP-OK",
                            "downloaded file survived reboot"):
                return 2
            if not wait_for(run_boot.last_log, "Server: SimpleHTTP", 1):
                print("PASS: stored file holds the body only (no headers)")
            else:
                print("FAIL: stored file still contains HTTP headers")
                return 2
        return 0
    finally:
        srv.shutdown()


if __name__ == "__main__":
    sys.exit(main())
