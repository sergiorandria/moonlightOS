#!/usr/bin/env python3
"""Per-slot diff of two generated initrd blobs (old.c new.c).

Used by tools/verify.sh S1e2 when the byte-compare fails, to name the
slot(s) that drifted instead of a bare 'stale' verdict: a TOC/size
change means source or slot-set drift; equal sizes with a handful of
bytes differing inside .text means codegen drift from a toolchain
snapshot change. Prints one line per differing slot; silent-ish exit 0
always (diagnostics must never fail the gate twice)."""
import re
import sys


def blob(path):
    try:
        txt = open(path).read()
    except OSError:
        return b"", []
    try:
        arr = txt.split("initrd_data[]")[1].split("};")[0]
    except IndexError:
        return b"", []
    data = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", arr))
    toc = [(n, int(o), int(s))
           for n, o, s in re.findall(r'\{\s*"([^"]+)",\s*(\d+),\s*(\d+)\s*\}', txt)]
    return data, toc


def main():
    if len(sys.argv) != 3:
        return 0
    old, toc_old = blob(sys.argv[1])
    new, toc_new = blob(sys.argv[2])
    by_old = {n: (o, s) for n, o, s in toc_old}
    by_new = {n: (o, s) for n, o, s in toc_new}
    for name in sorted(set(by_old) | set(by_new)):
        oo, so = by_old.get(name, (0, 0))
        on, sn = by_new.get(name, (0, 0))
        a, b = old[oo:oo + so], new[on:on + sn]
        if a == b:
            continue
        if so != sn:
            print(f"  slot {name}: size {so} -> {sn}")
        else:
            diff = sum(1 for x, y in zip(a, b) if x != y)
            print(f"  slot {name}: {diff} bytes differ ({so}B, same size:"
                  " codegen drift?)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
