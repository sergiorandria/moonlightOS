#!/bin/bash
# mkinitrd.sh - Build initrd from userspace ELFs
# Outputs kernel/initrd_data.c + kernel/initrd.h for embedding in kernel.
#
# Stage 3: mem_server.elf is FIRST (initrd index 0) and REQUIRED — the
# kernel SPAWNs index 0 into thread 2's VSpace at boot. The remaining ELFs
# are optional shell utilities (missing ones warn, as before).
#
# Layout: each ELF padded to a 4096 multiple; initrd_files[] records the
# real (unpadded) size so the ELF loader bounds-checks against it. The blob
# lives in the kernel image (.data); it does NOT consume frame-pool frames.

set -e

OUT_DIR="kernel"
INITRD_C="$OUT_DIR/initrd_data.c"
INITRD_H="$OUT_DIR/initrd.h"
ELF_DIR="userspace/build"

# ELF binaries to include (in order). Index 0 must be mem_server.elf.
# Every entry here must have a matching build rule in userspace/Makefile;
# do not list aspirational binaries (a missing entry used to warn forever).
# 
# Kernel boot loads (Production Microkernel):
#   Index 0  → tid 2 (mem_server, required)
#   Index 1  → tid 1 (moonsh shell - application)
#   Index 2  → unused (was adminvm)
#   Index 3  → tid 3 (console service - text rendering)
#   Index 4  → tid 4 (tty service - line discipline)
#   Index 5-7: 6 is the net service; 5 and 7 stay placeholders
#   Index 8  → tid 8 (vault service - FDE key management)
#   Index 9  → tid 9 (cryptblk driver - FDE block storage)
#   Index 10 → tid 10 (gui service - hardware driver)
#   Index 11 → the unmodified Linux program (`linux 11`), optional
#   Index 12 → Calculator app (spawned on demand by the display server)
#   Index 13 → Minesweeper app
#   Index 14 → Text Editor app
#   Index 15 → Character Map app
#   Index 16 → Solitaire app
#   Index 17 → Paint app
ELFS=(
    "mem_server.elf"      # 0 → tid 2
    "moonsh.elf"          # 1 → tid 1 (shell application)
    "UNUSED"              # 2 (placeholder)
    "console.elf"         # 3 → tid 3 (console service)
    "tty.elf"             # 4 → tid 4 (tty service)
    "linuxdemo.elf"       # 5 → the Linux ABI demo, spawned on demand by the
                          #     shell's `linux` builtin (V2_INV_LINUX_SPAWN).
                          #     Not spawned at boot: the personality demo runs
                          #     when a user asks for it.
    "net.elf"             # 6 → tid 6 (net service: virtio-net + IP stack)
    "UNUSED"              # 7 (placeholder)
    "vault.elf"           # 8 → tid 8 (vault service)
    "cryptblk.elf"        # 9 → tid 9 (cryptblk driver)
    "gui.elf"             # 10 → tid 10 (gui hardware driver)
    "native.elf"          # 11 the UNMODIFIED Linux program (zig + musl), run
                          #    on demand: `linux 11`. Optional: without zig
                          #    the slot stays empty and the command fails
                          #    cleanly instead of booting the wrong image.
    "calc.elf"            # 12 Calculator app: a standalone ELF the display
                          #    server spawns into an app compartment (11..19)
                          #    on demand. Apps own a window through the client
                          #    ABI; none of their code lives in the server.
    "mines.elf"           # 13 Minesweeper app (same compartment model)
    "editor.elf"          # 14 Text Editor app
    "charmap.elf"         # 15 Character Map app
    "solitaire.elf"       # 16 Solitaire app
    "paint.elf"           # 17 Paint app
    "files.elf"           # 18 Files app: File System + Trash in one
                          #    compartment, one window each
    "browser.elf"         # 19 Browser app: owns its window and the tunnel
                          #    round trip, so a host fetch blocks a
                          #    compartment instead of the display server
)
REQUIRED="mem_server.elf"

echo "Building initrd from userspace ELFs..."

# Create initrd image, tracking offsets/sizes for the TOC
TMP_INITRD=$(mktemp)
OFFSET=0
NAMES=()
OFFSETS=()
SIZES=()
for elf in "${ELFS[@]}"; do
    if [ "$elf" = "UNUSED" ]; then
        # Placeholder slot - keep index, emit empty
        echo "  UNUSED slot (index held for compatibility)"
        NAMES+=("UNUSED")
        OFFSETS+=("0")
        SIZES+=("0")
    elif [ -f "$ELF_DIR/$elf" ]; then
        echo "  Adding $elf..."
        # Pack a .comment-stripped copy: the section carries the producing
        # toolchain's version string (e.g. "clang version 23.1.5" locally
        # vs "Ubuntu clang version 23.1.8 (++2026...)" in CI, +72 bytes),
        # which made the §1e2 freshness gate fail on every clean CI
        # checkout regardless of source state (R5.4). .comment is
        # non-allocating; program headers are unaffected.
        STRIPPED=$(mktemp)
        cp "$ELF_DIR/$elf" "$STRIPPED"
        if command -v llvm-objcopy >/dev/null 2>&1; then
            llvm-objcopy --remove-section=.comment "$STRIPPED"
        elif command -v objcopy >/dev/null 2>&1; then
            objcopy --remove-section=.comment "$STRIPPED"
        fi
        SIZE=$(stat -c%s "$STRIPPED")
        # Pad to 4096 bytes
        cat "$STRIPPED" >> "$TMP_INITRD"
        rm -f "$STRIPPED"
        PAD=$((4096 - (SIZE % 4096)))
        if [ $PAD -ne 4096 ]; then
            dd if=/dev/zero bs=$PAD count=1 >> "$TMP_INITRD" 2>/dev/null
            OFFSET_NEXT=$((OFFSET + SIZE + PAD))
        else
            OFFSET_NEXT=$((OFFSET + SIZE))
        fi
        NAMES+=("$elf")
        OFFSETS+=("$OFFSET")
        SIZES+=("$SIZE")
        OFFSET=$OFFSET_NEXT
    else
        if [ "$elf" = "$REQUIRED" ]; then
            echo "  ERROR: required $elf not found (build it: make -C userspace build/mem_server.elf)"
            rm -f "$TMP_INITRD"
            exit 1
        fi
        # SPARSE SLOT (no compaction): indices are a pinned ABI (kboot's
        # initrd_lookup(0..10), shell_programs.h, test_shell_programs.c).
        # A missing optional keeps its index with size 0, which
        # initrd_lookup rejects (sz == 0 -> -1). Compacting here would
        # shift every later index and boot the WRONG image (isolation
        # break: e.g. net entered as firewall with firewall's MMIO).
        echo "  WARNING: $elf not found, emitting empty slot (index held)"
        NAMES+=("$elf (missing)")
        OFFSETS+=("0")
        SIZES+=("0")
    fi
done

# Generate header FIRST (initrd_data.c includes it for the TOC type)
NUM_FILES=${#NAMES[@]}
{
echo "#ifndef INITRD_H"
echo "#define INITRD_H"
echo "#include <stdint.h>"
echo "typedef struct { const char *name; uint32_t offset; uint32_t size; } initrd_file_t;"
echo "extern uint8_t initrd_data[];"
echo "extern uint32_t initrd_size;"
echo "extern uint32_t initrd_num_frames;"
echo "extern initrd_file_t initrd_files[];"
echo "extern uint32_t initrd_num_files;"
echo "void initrd_init(void);"
echo "int initrd_lookup(uint32_t idx, const uint8_t **out_ptr, uint32_t *out_size);"
echo "#endif"
} > "$INITRD_H"
echo "Generating $INITRD_H ($NUM_FILES files)..."

# Generate C array
INITRD_SIZE=$(stat -c%s "$TMP_INITRD")
NUM_FRAMES=$(( (INITRD_SIZE + 4095) / 4096 ))

echo "Generating $INITRD_C..."
echo "// Auto-generated by mkinitrd.sh" > "$INITRD_C"
echo "#include <stdint.h>" >> "$INITRD_C"
echo "#include \"initrd.h\"" >> "$INITRD_C"
echo "" >> "$INITRD_C"
echo "uint8_t initrd_data[] __attribute__((aligned(4096))) = {" >> "$INITRD_C"

# Convert binary to hex (flat array, no nested arrays)
od -An -tx1 -v "$TMP_INITRD" | sed 's/^[[:space:]]*//' | sed 's/[[:space:]]\+$//' | sed 's/[[:space:]]\+/, 0x/g' | sed 's/^/  0x/' | sed 's/$/,/' >> "$INITRD_C"

echo "};" >> "$INITRD_C"
echo "" >> "$INITRD_C"
echo "uint32_t initrd_size = $INITRD_SIZE;" >> "$INITRD_C"
echo "uint32_t initrd_num_frames = $NUM_FRAMES;" >> "$INITRD_C"
echo "" >> "$INITRD_C"
echo "initrd_file_t initrd_files[] = {" >> "$INITRD_C"
for i in "${!NAMES[@]}"; do
    echo "  { \"${NAMES[$i]}\", ${OFFSETS[$i]}, ${SIZES[$i]} }," >> "$INITRD_C"
done
echo "};" >> "$INITRD_C"
echo "uint32_t initrd_num_files = $NUM_FILES;" >> "$INITRD_C"

rm -f "$TMP_INITRD"
echo "Done: $INITRD_SIZE bytes ($NUM_FRAMES frames, $NUM_FILES files)"
