#!/bin/bash
set -euo pipefail
echo "=== Moonlight verification (v2 single codebase) ==="
echo "[1/4] Host unit tests"
ABI="-I userspace/abi"
LIBCINC="-I userspace/libc/include -I userspace/abi"
# Shared include set for the seven shipping kernel/userspace suites added to
# §1f (test_elf, test_frames, test_spawn_reuse, test_fork_resume, test_tcp,
# test_ipc_integration, test_qube_destroy_auth, test_blk_hal,
# test_console_gui_layout). The three shell
# suites keep their own per-suite flags: test_shell_readline takes
# -I userspace/include because its included userspace/sh/shell_tty.c pulls in
# services/ipc_helpers.h (without it the TU does not compile), and
# test_moonsh_busybox / test_shell_feed take no -I dirs.
SHIPINC="-I userspace/include -I kernel -I userspace/abi -I userspace/libc/include -I userspace/net"

# --- Fail aggregation for host tests ----------------------------------------
# A bare `cmd || echo "FAIL: cmd"` exits 0 under `set -e`, so a broken test
# still produced a green gate. run_test records every failure in FAILED and the
# script exits non-zero before the summary if any occurred.
# run_test always returns 0: one failure must not abort the run (otherwise the
# rest of the gate would never execute and stay hidden); the FAILED check below
# is the single kill switch.
FAILED=0
run_test() {
  local label="$1"; shift
  if "$@"; then
    return 0
  fi
  echo "FAIL: $label"
  FAILED=$((FAILED + 1))
  return 0
}

# run_optional <label> <cmd...>
# Environment-optional stage. The only such stages are the clang-gated
# userspace/kernel builds: with no clang they cannot run at all, so they print
# SKIP and do not fail the gate. If clang IS present a genuine build failure is
# fatal and is aggregated like any other.
run_optional() {
  local label="$1"; shift
  if "$@"; then
    return 0
  fi
  if command -v clang &>/dev/null; then
    echo "FAIL: $label"
    FAILED=$((FAILED + 1))
  else
    echo "SKIP: $label (clang not found)"
  fi
  return 0
}

echo "[1a] ABI regression: uintptr_t must be 8 bytes (PLAN 3)"
run_test abi-uintptr bash -c "gcc $ABI -o /tmp/test_abi tests/test_abi.c && /tmp/test_abi"
run_test abi-static-assert bash -c 'echo "#include <stdint.h>
_Static_assert(sizeof(uintptr_t)==8, \"uintptr_t is not 8 bytes\");" | clang --target=riscv64-unknown-elf -mabi=lp64 -I$(clang --print-resource-dir)/include -ffreestanding -fsyntax-only -xc - && echo "PASS: cross static_assert 8 bytes (freestanding, no -I/usr/include)"'
echo "[1b] userspace servers (host sim)"
run_test test_sched_server bash -c "gcc $ABI -o /tmp/test_sched_server tests/test_sched_server.c userspace/sched_server/server.c && /tmp/test_sched_server"
run_test test_vfs bash -c "gcc $ABI -o /tmp/test_vfs tests/test_vfs.c userspace/vfs_server/server.c 2>&1 && /tmp/test_vfs"
run_test test_vfs_ipc bash -c "gcc -Wall -Wextra -Werror $ABI -o /tmp/test_vfs_ipc tests/test_vfs_ipc.c 2>&1 && /tmp/test_vfs_ipc"
echo "[1c] userspace drivers host-sim (frozen v1 ABI headers in userspace/abi)"
run_test test_uart bash -c "gcc -Wall -Wextra -Werror $ABI -o /tmp/test_uart tests/test_uart.c && /tmp/test_uart"
run_test test_timer bash -c "gcc -Wall -Wextra -Werror $ABI -o /tmp/test_timer tests/test_timer.c && /tmp/test_timer"
run_test test_rtc bash -c "gcc -Wall -Wextra -Werror $ABI -o /tmp/test_rtc tests/test_rtc.c && /tmp/test_rtc"
run_test test_power bash -c "gcc -Wall -Wextra -Werror $ABI -o /tmp/test_power tests/test_power.c && /tmp/test_power"
echo "[1d] freestanding libc host-sim"
run_test test_libc bash -c "gcc $LIBCINC -o /tmp/test_libc tests/test_libc.c userspace/libc/src/string.c userspace/libc/src/stdlib.c userspace/libc/src/stdio.c userspace/libc/src/ctype.c userspace/libc/src/time.c userspace/libc/src/errno.c userspace/libc/src/math.c userspace/libc/src/wchar.c userspace/libc/src/wctype.c userspace/libc/src/signal.c userspace/libc/src/fenv.c userspace/libc/src/locale.c userspace/libc/src/scanf.c userspace/libc/src/getopt.c userspace/libc/src/env.c userspace/libc/src/strings.c userspace/libc/src/spawn.c userspace/libc/src/proc.c 2>&1 && /tmp/test_libc"
# R3.4: detached threads must free their slot (and stack) so the table
# does not fill; links the real host-sim pthread.c, not host pthreads.
run_test test_pthread_detach bash -c "gcc -Wall -Wextra -Werror -I userspace/libc/include -I userspace/abi -pthread -o /tmp/test_pthread_detach tests/test_pthread_detach.c userspace/libc/src/pthread.c userspace/libc/src/errno.c -ldl 2>&1 && timeout 60 /tmp/test_pthread_detach"
run_test test_newlibc bash -c "gcc $LIBCINC -o /tmp/test_newlibc tests/test_newlibc.c userspace/libc/src/complex.c userspace/libc/src/monetary.c userspace/libc/src/langinfo.c userspace/libc/src/iconv.c userspace/libc/src/locale.c userspace/libc/src/math.c userspace/libc/src/nltypes.c userspace/libc/src/threads.c userspace/libc/src/stdlib.c userspace/libc/src/string.c userspace/libc/src/errno.c -lm 2>&1 && /tmp/test_newlibc"
run_test test_batch4 bash -c "gcc $LIBCINC -o /tmp/test_batch4 tests/test_batch4.c userspace/libc/src/string.c userspace/libc/src/stdlib.c userspace/libc/src/stdio.c userspace/libc/src/errno.c userspace/libc/src/time.c userspace/libc/src/file.c userspace/libc/src/unistd.c userspace/libc/src/proc.c userspace/libc/src/fcntl.c userspace/libc/src/signal.c userspace/libc/src/math.c userspace/libc/src/wchar.c userspace/libc/src/wctype.c userspace/libc/src/locale.c -lm 2>&1 && /tmp/test_batch4"
run_test test_batch5 bash -c "gcc $LIBCINC -o /tmp/test_batch5 tests/test_batch5.c userspace/libc/src/syscall.c userspace/libc/src/crypt.c userspace/libc/src/ether.c userspace/libc/src/execinfo.c userspace/libc/src/fmtmsg.c userspace/libc/src/libgen.c userspace/libc/src/ndbm.c userspace/libc/src/search.c userspace/libc/src/sendfile.c userspace/libc/src/shadow.c userspace/libc/src/sysevent.c userspace/libc/src/sysvipc.c userspace/libc/src/utmpx.c userspace/libc/src/ptimer.c userspace/libc/src/aio.c userspace/libc/src/string.c userspace/libc/src/stdlib.c userspace/libc/src/stdio.c userspace/libc/src/errno.c userspace/libc/src/time.c userspace/libc/src/file.c userspace/libc/src/dir.c userspace/libc/src/unistd.c userspace/libc/src/fcntl.c userspace/libc/src/signal.c userspace/libc/src/pthread.c userspace/libc/src/math.c userspace/libc/src/wchar.c userspace/libc/src/wctype.c userspace/libc/src/locale.c -lm -lpthread 2>&1 && timeout 60 /tmp/test_batch5"
run_test test_batch6 bash -c "gcc $LIBCINC -o /tmp/test_batch6 tests/test_batch6.c userspace/libc/src/sysstat.c userspace/libc/src/netif.c userspace/libc/src/stropts.c userspace/libc/src/string.c userspace/libc/src/stdlib.c userspace/libc/src/stdio.c userspace/libc/src/errno.c userspace/libc/src/time.c userspace/libc/src/file.c userspace/libc/src/statvfs.c userspace/libc/src/dir.c userspace/libc/src/unistd.c userspace/libc/src/fcntl.c userspace/libc/src/signal.c userspace/libc/src/math.c -lm 2>&1 && /tmp/test_batch6"
echo "[1e] userspace ELFs + driver compile gates (freestanding rv64 -Werror)"
run_optional userspace-ELFs bash -c 'set -o pipefail; make -C userspace 2>&1 | tail -n 2'
run_optional userspace-drivers bash -c 'set -o pipefail; make -C userspace drivers 2>&1 | tail -n 3'
run_optional userspace-stubs bash -c 'set -o pipefail; make -C userspace stubs 2>&1 | tail -n 3'
run_optional vault-cryptblk-ELFs bash -c 'set -o pipefail; make -C userspace build/vault.elf build/cryptblk.elf 2>&1 | tail -n 3'
# §1e2 — initrd blob freshness (R0.6). The check regenerates the blob from
# userspace/build/*.elf and requires kernel/initrd_data.c + kernel/initrd.h to
# come out byte-identical, i.e. the blob must match the ELFs §1e just built.
# mkinitrd.sh contributes determinism (no timestamps, host paths or
# randomness), but byte-identity ALSO requires the ELF-producing toolchain
# (clang + lld) to be reproducible on this host: an ELF whose bytes differ for
# the same source (e.g. a different toolchain build) makes this check fail on
# an otherwise up-to-date tree. Cross-host ELF bit-reproducibility is tracked
# as R5.4 (plan Phase 5); this stage assumes a deterministic local toolchain.
#
# The invariant is "blob == regeneration", not "blob == HEAD": a pre-commit
# run legitimately has a blob that is consistent with freshly built ELFs but
# not yet committed. Snapshot the working tree before regenerating and require
# the rewrite to be a no-op; a committed blob that lags the ELFs is still
# caught in CI's clean checkout (regeneration changes the snapshot).
echo "[1e2] initrd freshness (regenerate from userspace ELFs; must be a byte-identical no-op)"
INITRD_FILES=(kernel/initrd_data.c kernel/initrd.h)
if [ ! -f userspace/build/mem_server.elf ]; then
  # Same environment-optional carve-out as §1e: with no ELFs there is nothing to
  # regenerate from, and kernel/Makefile deliberately falls back to the committed
  # blob so a standalone `make -C kernel` still builds (PARTIAL, not red).
  echo "SKIP: initrd freshness (userspace/build/mem_server.elf absent; nothing to regenerate from)"
else
  initrd_stale=0
  # The invariant this stage enforces is "the blob matches the ELFs just
  # built", not "the blob is committed". The old pre-check compared against
  # HEAD, so every legitimate pre-commit run failed as "dirty" even when the
  # blob had been regenerated correctly — which made the gate unusable
  # between an edit and its commit. Snapshot the working tree instead and
  # require regeneration to be a no-op; §1e2 in CI (clean checkout) still
  # catches a committed blob that lags the ELFs.
  INITRD_SNAP=/tmp/initrd_before
  rm -rf "$INITRD_SNAP"
  mkdir -p "$INITRD_SNAP"
  for f in "${INITRD_FILES[@]}"; do
    cp "$f" "$INITRD_SNAP/$(basename "$f")"
  done
  if ! tools/mkinitrd.sh > /tmp/mkinitrd_gate.log 2>&1; then
    echo "FAIL: tools/mkinitrd.sh failed"
    sed 's/^/  /' /tmp/mkinitrd_gate.log
    initrd_stale=1
  fi
  for f in "${INITRD_FILES[@]}"; do
    if ! cmp -s "$f" "$INITRD_SNAP/$(basename "$f")"; then
      echo "FAIL: initrd blob stale: $f was not generated from userspace/build/*.elf"
      # Name the drifting slot(s): size changes mean source/slot drift,
      # same-size few-byte diffs mean toolchain codegen drift (R5.4).
      python3 tools/initrd_diff.py "$INITRD_SNAP/$(basename "$f")" "$f" 2>/dev/null || true
      echo "  fix: tools/regen-initrd-ci.sh (regenerate with the CI toolchain)"
      initrd_stale=1
    fi
  done
  if [ "$initrd_stale" -eq 0 ]; then
    echo "PASS: initrd blob matches userspace/build/*.elf"
    # Uncommitted is not a failure: the blob is consistent with the ELFs and
    # will be committed with them. Record it so a clean checkout is obvious.
    if ! git diff --quiet -- "${INITRD_FILES[@]}"; then
      echo "NOTE: initrd blob differs from HEAD (uncommitted; consistent with current ELFs)"
    fi
  else
    FAILED=$((FAILED + 1))
  fi
fi
# §1e3 — user image window. Every ELF linked at V2_U_END is copied into the
# per-thread 32-page window (V2_VPN_SLOTS); one page over and the boot-time
# loader parks the spawn with a bare "[spawn] shell ELF FAIL; parked". That
# failure is invisible to the host tests and only shows up in §4, so check the
# ELF program headers here where the message can name the offending segment.
# The limits are parsed from the kernel headers, never hardcoded, so the gate
# tracks caps.h/ipc.h instead of drifting from them.
echo "[1e3] user image window (0x80800000-linked ELFs must fit V2_VPN_SLOTS pages)"
if ! command -v llvm-readelf >/dev/null 2>&1; then
  echo "SKIP: user image window (llvm-readelf absent)"
elif ! compgen -G "userspace/build/*.elf" >/dev/null 2>&1; then
  echo "SKIP: user image window (no userspace/build/*.elf; §1e did not run)"
elif python3 - <<'USER_WINDOW_PY'
import glob, re, subprocess, sys

def kdefine(path, name):
    m = re.search(r'^\s*#define\s+' + name + r'\s+(\S+)', open(path).read(), re.M)
    if not m:
        print(f"FAIL: user image window: {name} not found in {path} (fail closed)")
        sys.exit(1)
    return m.group(1)

try:
    slots = int(kdefine('kernel/caps.h', 'V2_VPN_SLOTS').rstrip('ULul'), 0)
    base = int(kdefine('kernel/ipc.h', 'V2_U_END').rstrip('ULul'), 0)
except ValueError:
    print("FAIL: user image window: cannot parse V2_VPN_SLOTS / V2_U_END")
    sys.exit(1)

bad, checked = [], 0
for path in sorted(glob.glob('userspace/build/*.elf')):
    out = subprocess.run(['llvm-readelf', '-l', path],
                         capture_output=True, text=True)
    if out.returncode != 0:
        print(f"FAIL: user image window: llvm-readelf failed on {path}")
        sys.exit(1)
    loads = []
    for line in out.stdout.splitlines():
        f = line.split()
        if len(f) >= 6 and f[0] == 'LOAD':      # type off vaddr paddr filesz memsz
            loads.append((int(f[2], 16), int(f[5], 16)))
    # Only v2 user images live at V2_U_END; linux_demo.elf is linked at
    # 0x81000000 with user.ld and is not loaded through this window.
    if not loads or loads[0][0] != base:
        continue
    checked += 1
    for vaddr, memsz in loads:
        npages = (memsz + 4095) // 4096
        vpn = (vaddr - base) >> 12
        if vpn + npages > slots:
            bad.append(f"{path}: LOAD at {vaddr:#x} memsz {memsz:#x} spans "
                       f"vpns {vpn}..{vpn + npages - 1}, past {slots - 1} "
                       f"({vpn + npages - slots} page(s) over)")

if bad:
    print(f"FAIL: user image window: image exceeds {slots} pages "
          f"({slots * 4096 // 1024} KiB at {base:#x})")
    for line in bad:
        print("  " + line)
    print("  This would fail at boot as \"[spawn] <name> ELF FAIL; parked\".")
    print("  Shrink the image (de-inline cold paths, move .bss to a shared frame).")
    sys.exit(1)

print(f"PASS: user image window ({checked} ELFs fit {slots} pages = "
      f"{slots * 4096 // 1024} KiB at {base:#x})")
USER_WINDOW_PY
then
  :
else
  FAILED=$((FAILED + 1))
fi
echo "[1e4] native x86_64 Linux-ABI libc demo"
# The host-x86_64 target keeps the frozen rv64 Linux ABI (syscall numbers and
# struct stat) and translates at the syscall boundary. It only runs natively on
# an x86_64 Linux host; anywhere else the target is still buildable but not
# executable, so the stage is skipped rather than falsely red.
if [ "$(uname -m)" != "x86_64" ]; then
  echo "SKIP: native x86_64 demo (host is $(uname -m))"
elif ! command -v clang >/dev/null 2>&1; then
  echo "SKIP: native x86_64 demo (clang not found)"
else
  run_test host-x86_64-demo bash -c 'set -o pipefail; make -C userspace host-x86_64 >/tmp/host_x86_64_build.log 2>&1 && ./userspace/build/linux_demo-x86_64.elf >/tmp/host_x86_64_run.log 2>&1 && grep -qF "[LINUX-DEMO] ALL PASS" /tmp/host_x86_64_run.log || { cat /tmp/host_x86_64_build.log /tmp/host_x86_64_run.log 2>/dev/null; exit 1; }'
fi

echo "[1f] v2 kernel build + Stage-2/3 host tests"
run_test test_v2ipc bash -c "clang -Wall -Wextra -Werror -o /tmp/test_v2ipc tests/test_v2ipc.c 2>&1 && /tmp/test_v2ipc"
run_test test_v2caps bash -c "clang -Wall -Wextra -Werror -o /tmp/test_v2caps tests/test_v2caps.c 2>&1 && /tmp/test_v2caps"
run_test test_qlabels bash -c "clang -Wall -Wextra -Werror -o /tmp/test_qlabels tests/test_qlabels.c 2>&1 && /tmp/test_qlabels"
run_test test_qube_policy bash -c "clang -Wall -Wextra -Werror -o /tmp/test_qube_policy tests/test_qube_policy.c 2>&1 && /tmp/test_qube_policy"
run_test test_qargs bash -c "clang -Wall -Wextra -Werror -o /tmp/test_qargs tests/test_qargs.c 2>&1 && /tmp/test_qargs"
run_test test_netfw bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_netfw tests/test_netfw.c 2>&1 && /tmp/test_netfw"
run_test test_aead bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_aead tests/test_aead.c 2>&1 && /tmp/test_aead"
run_test test_crypt bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_crypt tests/test_crypt.c 2>&1 && /tmp/test_crypt"
# R3.1 seed handoff: four words from vault qube 6 or fail closed; two
# independently reseeded DRBG streams must derive different KEKs.
run_test test_fde_seed bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_fde_seed tests/test_fde_seed.c 2>&1 && /tmp/test_fde_seed"
run_test test_argon2id bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_argon2id tests/test_argon2id.c 2>&1 && /tmp/test_argon2id"
run_test test_gui bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_gui tests/test_gui.c 2>&1 && /tmp/test_gui"
# Taskbar tray clock: 12-hour format, the plausibility gate, and the RTC's
# two-register read (userspace/gui/clock.h, host-testable).
run_test test_gui_clock bash -c "gcc -Wall -Wextra -Werror -I userspace/gui -o /tmp/test_gui_clock tests/test_gui_clock.c 2>&1 && /tmp/test_gui_clock"
run_test test_apps bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_apps tests/test_apps.c 2>&1 && /tmp/test_apps"
run_test test_app_batch bash -c "gcc -Wall -Wextra -Werror -I userspace -I userspace/include -o /tmp/test_app_batch tests/test_app_batch.c 2>&1 && /tmp/test_app_batch"
# D5/D6: pin the kernel display windows against the userspace BAR/VBE policy.
run_test test_gui_pci bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_gui_pci tests/test_gui_pci.c 2>&1 && /tmp/test_gui_pci"
run_test test_explorer bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_explorer tests/test_explorer.c 2>&1 && /tmp/test_explorer"
# Browser document model: URL normalisation, HTML-to-text streaming,
# word wrap, scroll bounds and the Back stack (userspace/gui/browser.h).
run_test test_browser bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_browser tests/test_browser.c 2>&1 && /tmp/test_browser"
# Host tunnel proxy: RFC 8439 vector plus our frame encoding round trip.
run_test moon_proxy bash -c "python3 tools/moon_proxy.py --selftest"
# Child controls: the USER window-tree model (userspace/gui/ctrl.h) that
# the calculator's buttons and any future dialog use.
run_test test_ctrl bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_ctrl tests/test_ctrl.c 2>&1 && /tmp/test_ctrl"
# Window menus: wire records, title columns, popup geometry and keyboard
# order (userspace/gui/menu.h), shared by the server and the apps.
run_test test_menu bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_menu tests/test_menu.c 2>&1 && /tmp/test_menu"
run_test test_compositor bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_compositor tests/test_compositor.c 2>&1 && /tmp/test_compositor"
run_test test_irq bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_irq tests/test_irq.c 2>&1 && /tmp/test_irq"
# Supervision policy: stateless boot services respawn within budget;
# vault/cryptblk (key material) and unregistered tids never do.
run_test test_supervise bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_supervise tests/test_supervise.c 2>&1 && /tmp/test_supervise"
# Differential bridge: sched_pick.h offset loop vs set semantics
# (Isabelle V2_A pick_rot_agrees covers the same equivalence by eval).
run_test test_sched_pick bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_sched_pick tests/test_sched_pick.c 2>&1 && /tmp/test_sched_pick"
# Differential bridge: caps.h mint/grant vs V2_D d_mint/d_grant reference
# ({R,W} domain; X/QX/junk rights fail in both). Eval scenarios in V2_D.
run_test test_caps_bridge bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_caps_bridge tests/test_caps_bridge.c 2>&1 && /tmp/test_caps_bridge"
# Differential bridge: ipc.h ring primitives vs list-semantics reference
# (V2_C queue behavior; drop_last compaction + wrap stress included).
run_test test_ipc_bridge bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_ipc_bridge tests/test_ipc_bridge.c 2>&1 && /tmp/test_ipc_bridge"
run_test test_dev_leaves bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_dev_leaves tests/test_dev_leaves.c 2>&1 && /tmp/test_dev_leaves"
# R1.4 validated DMA window + ring builder (kernel/dma_window.h pure model).
run_test test_dma_window bash -c "gcc -Wall -Wextra -Werror -I kernel -o /tmp/test_dma_window tests/test_dma_window.c 2>&1 && /tmp/test_dma_window"
# K12: frame copy span is bounded to one frame (4 KB).
run_test test_frame_copy bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_frame_copy tests/test_frame_copy.c 2>&1 && /tmp/test_frame_copy"
run_test test_net_stack bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c 2>&1 && /tmp/test_net_stack"
run_test test_stub_drivers bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_stub_drivers tests/test_stub_drivers.c 2>&1 && /tmp/test_stub_drivers"
run_test test_input bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_input tests/test_input.c 2>&1 && /tmp/test_input"
run_test test_virtio_input bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_virtio_input tests/test_virtio_input.c 2>&1 && /tmp/test_virtio_input"
run_test test_driver_bounds bash -c "gcc -Wall -Wextra -Werror -I userspace/abi -o /tmp/test_driver_bounds tests/test_driver_bounds.c 2>&1 && /tmp/test_driver_bounds"
run_test test_rng bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_rng tests/test_rng.c 2>&1 && /tmp/test_rng"
run_test test_abi_sync bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_abi_sync tests/test_abi_sync.c 2>&1 && /tmp/test_abi_sync"
# Topology: the qrexec broker's routing tables (qube -> tid, rpc -> qube) are
# derived in userspace/include/services/topology.h. Nothing in the compiler
# ties them to where kboot actually spawns each service, so this test asserts
# that every isolated service owns the qube it is placed in and that each
# routed rpc reaches the compartment that answers it.
run_test test_topology bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_topology tests/test_topology.c 2>&1 && /tmp/test_topology"
# S8: reply matching, bounded deferred stash, overflow-driven backpressure.
run_test test_ipc_helpers bash -c "gcc -Wall -Wextra -Werror -I userspace/include -I userspace/abi -o /tmp/test_ipc_helpers tests/test_ipc_helpers.c userspace/lib/ipc_helpers.c 2>&1 && /tmp/test_ipc_helpers"
# Machine lifecycle (V2_POWER -> SBI SRST): the pure action/encoding model the
# kernel TU consumes (kernel/power.h), and the shell's routing of poweroff /
# reboot to the kernel hook (userspace/sh/shell_power.c).
run_test test_power_sbi bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_power_sbi tests/test_power_sbi.c 2>&1 && /tmp/test_power_sbi"
run_test test_shell_power bash -c "gcc -O2 -no-pie -o /tmp/test_shell_power tests/test_shell_power.c 2>&1 && /tmp/test_shell_power"
run_test test_shell_programs bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_shell_programs tests/test_shell_programs.c 2>&1 && /tmp/test_shell_programs"
# --- Shipping-suite coverage (Task 0.4) -------------------------------------
# Nine real suites that were never gated. The three shell suites cover the
# shipping engine: test_moonsh_busybox #includes userspace/sh/shell_core.h and
# test_shell_readline #includes userspace/sh/shell_tty.c (which pulls
# shell_core.h -> shell_vfs.h), while test_shell_feed ports the sh_feed KATs
# from the retired dead-engine tests test_shell/test_shell_vfs. The other seven
# cover kernel/user memory, ELF loading, TCP, IPC and device paths.
run_test test_shell_readline bash -c "gcc -O2 -I userspace/include -o /tmp/test_shell_readline tests/test_shell_readline.c 2>&1 && /tmp/test_shell_readline"
run_test test_moonsh_busybox bash -c "gcc -O2 -no-pie -o /tmp/test_moonsh tests/test_moonsh_busybox.c 2>&1 && /tmp/test_moonsh"
run_test test_shell_feed bash -c "gcc -O2 -no-pie -o /tmp/test_shell_feed tests/test_shell_feed.c 2>&1 && /tmp/test_shell_feed"
# package manager: install/remove/db + a hostile manifest that must never
# write outside /pkg (the pkg_path_ok traversal case is pinned here).
run_test test_shell_pkg bash -c "gcc -O2 -no-pie -I userspace/abi -I userspace/libc/include -o /tmp/test_shell_pkg tests/test_shell_pkg.c 2>&1 && /tmp/test_shell_pkg"
# Log policy: the serial terminal shows bring-up + warnings, never per-event
# trace, and a readiness marker prints exactly once. Pins services/u_log.h.
run_test test_u_log bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_u_log tests/test_u_log.c 2>&1 && /tmp/test_u_log"
# Linux ABI personality: number mapping, the no-shadow rule, the error
# convention, fd/count bounds and brk semantics (kernel/linux_abi.h).
run_test test_linux_abi bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_linux_abi tests/test_linux_abi.c 2>&1 && /tmp/test_linux_abi"
run_test test_elf bash -c "gcc -O2 $SHIPINC -o /tmp/test_elf tests/test_elf.c 2>&1 && /tmp/test_elf"
run_test test_frames bash -c "gcc -O2 $SHIPINC -o /tmp/test_frames tests/test_frames.c 2>&1 && /tmp/test_frames"
# Model<->impl bridge: frames.h first-fit vs vm_frames.c live allocator
# (identical allocation identity required; caught frame_free(0) drift).
run_test test_frame_bridge bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_frame_bridge tests/test_frame_bridge.c 2>&1 && /tmp/test_frame_bridge"
# R1.6/K7: SPAWN slot reuse must reclaim cap-only frames (host-compiles the
# real kernel/syscall_proc.c with stubbed siblings).
run_test test_spawn_reuse bash -c "gcc -O2 $SHIPINC -o /tmp/test_spawn_reuse tests/test_spawn_reuse.c 2>&1 && /tmp/test_spawn_reuse"
# R1.7/K5: FORK child resumes at the parent's post-ecall PC on its own stack.
run_test test_fork_resume bash -c "gcc -O2 $SHIPINC -o /tmp/test_fork_resume tests/test_fork_resume.c 2>&1 && /tmp/test_fork_resume"
run_test test_tcp bash -c "gcc -O2 $SHIPINC -o /tmp/test_tcp tests/test_tcp.c 2>&1 && /tmp/test_tcp"
run_test test_ipc_integration bash -c "gcc -O2 $SHIPINC -o /tmp/test_ipc_integration tests/test_ipc_integration.c 2>&1 && /tmp/test_ipc_integration"
# Live IPC policy (deadlock) + kernel monitor are compiled into the S-mode
# image. The inert flow-control/priority modules were removed (K13), so the
# host test links only the modules the kernel actually ships.
run_test test_ipc_production bash -c "gcc -Wall -Wextra -Werror -o /tmp/test_ipc_production tests/test_ipc_production.c kernel/ipc_deadlock.c kernel/kernel_monitor.c 2>&1 && /tmp/test_ipc_production"
# Deterministic (fixed-seed) adversarial pass over the inline v2 queue code in
# kernel/ipc.h used by syscall_ipc.c/syscall_asend.c.
run_test fuzz_ipc_syscalls bash -c "gcc -Wall -Wextra -Werror -O2 -o /tmp/fuzz_ipc_syscalls tests/fuzz_ipc_syscalls.c 2>&1 && /tmp/fuzz_ipc_syscalls"
# Parser fuzz (seeded, ASan in the SAN section): DNS wire parse/build,
# Ethernet/IP/TCP RX (heap-exact frames), shell line assembly.
run_test fuzz_dns bash -c "gcc -Wall -Wextra -Werror -O2 -o /tmp/fuzz_dns tests/fuzz_dns.c 2>&1 && /tmp/fuzz_dns"
run_test fuzz_net_rx bash -c "gcc -O2 $SHIPINC -o /tmp/fuzz_net_rx tests/fuzz_net_rx.c 2>&1 && /tmp/fuzz_net_rx"
run_test fuzz_dhcp bash -c "gcc -O2 $SHIPINC -o /tmp/fuzz_dhcp tests/fuzz_dhcp.c 2>&1 && /tmp/fuzz_dhcp"
run_test fuzz_shell_feed bash -c "gcc -O2 -no-pie -o /tmp/fuzz_shell_feed tests/fuzz_shell_feed.c 2>&1 && timeout 120 /tmp/fuzz_shell_feed"
# Compile-only: bench_ipc_production emits timings, not a pass/fail signal, so
# running it in the gate would add noise. A build check keeps it from rotting;
# run /tmp/bench_ipc_production manually when changing the queue path.
run_test bench_ipc_production bash -c "gcc -Wall -Wextra -Werror -O2 -o /tmp/bench_ipc_production tests/bench_ipc_production.c 2>&1"
run_test test_qube_destroy_auth bash -c "gcc -O2 $SHIPINC -o /tmp/test_qube_destroy_auth tests/test_qube_destroy_auth.c 2>&1 && /tmp/test_qube_destroy_auth"
run_test test_blk_hal bash -c "gcc -O2 $SHIPINC -o /tmp/test_blk_hal tests/test_blk_hal.c 2>&1 && /tmp/test_blk_hal"
run_test test_console_gui_layout bash -c "gcc -O2 $SHIPINC -o /tmp/test_console_gui_layout tests/test_console_gui_layout.c 2>&1 && /tmp/test_console_gui_layout"
# R3.8: console/tty receive-side bounds. Drives the real service main loops
# with scripted IPC whose len/max_len exceed the concrete struct payload.
run_test test_service_bounds bash -c "gcc -Wall -Wextra -Werror -I userspace/include -I userspace/console -I userspace/tty -I userspace/abi -o /tmp/test_service_bounds tests/test_service_bounds.c userspace/console/console.c userspace/tty/tty.c 2>&1 && /tmp/test_service_bounds"
# R1.1 private per-thread stacks: host model for kernel/stack_layout.h
# (register/top/lo/hi bounds + pairwise-disjoint layout inside UBASE_STACK).
run_test test_stack_isolation bash -c "clang -Wall -Wextra -Werror -o /tmp/test_stack_isolation tests/test_stack_isolation.c 2>&1 && /tmp/test_stack_isolation"
# Delete the kernel artifact before building so a failed `make -C kernel` cannot
# be masked by a stale ELF from an earlier successful run: with no ELF, §1g's
# linker/rodata gates SKIP and §4 (QEMU) refuses to boot a binary this run never
# produced. (§3 rebuilds from `make clean` afterwards, so this also fixes the
# §1g window between the two builds.)
rm -f kernel/build/moonlight.elf
run_optional kernel-build bash -c 'set -o pipefail; make -C kernel 2>&1 | tail -n 1'
# SOLID module budget (production-ready): every S-mode kernel TU <= 500
# lines, kboot (orchestration only) <= 200. seL4-style file-per-concern.
# Caps are named constants so each bound is reviewable in one place.
KERNEL_TU_MAX=500  # default cap: every S-mode kernel TU
KBOOT_C_MAX=200    # kboot.c: boot orchestration only
USER_C_MAX=700     # user.c: hand-written U-mode payload TU. Byte-at-a-time
                   # `uputc` emission with no literal pool keeps it larger than
                   # the 500-line kernel-TU budget, but it is a hard bound
                   # (647 lines today, ~50 lines of headroom).
LINUX_ABI_C_MAX=960 # linux_abi.c: the Linux syscall translator - number
                   # table, argument marshalling, brk/mmap over the frame
                   # window, clock, the startup-stack builder, and the
                   # stage-1 descriptor table (openat/read/close over the two
                   # device nodes). It is ONE concern ("be Linux here"), so it
                   # carries its own bound instead of being split along
                   # arbitrary lines; 938 lines today, ~20 of headroom before
                   # it must earn more.
#
# The TU list is DERIVED, not hand-maintained (Task 0.7). It used to be a
# hard-coded list, so a TU added to kernel/Makefile's SRC_C was silently
# unchecked. `make -p -n` prints make's variable database WITHOUT running
# recipes and joins `\`-continued assignments onto one line; a sed filter
# then pulls the SRC_C / SRC_S values.
#
# Fail closed, SRC_C and SRC_S INDEPENDENTLY: either extraction being empty is
# a failure. Testing only the union is not enough -- SRC_S always yields the
# .S files, so a failed SRC_C extraction would leave a non-empty union and
# print PASS while silently dropping every `.c` TU from the cap.
#
# Scope stays the kernel proper: the one SRC_C entry that is not a kernel
# module is initrd_data.c, a machine-generated byte blob (tools/mkinitrd.sh,
# ~15.6k lines), excluded by name from the derived list. user.c IS checked --
# it is a hand-written TU that kernel/Makefile compiles with kernel flags (and
# §1g gates its object), so it carries its own bound (USER_C_MAX) rather than
# escaping the budget. Every other name in SRC_C/SRC_S is checked, so a newly
# added TU is covered automatically.
kernel_line_budget() {
  local mkdb src_c src_s tus over kboot_n bad=0
  # Capture make's variable database once; a `make` failure degrades to the
  # fail-closed guard rather than a bare `set -e` abort (pipefail).
  mkdb=$(make -C kernel --no-print-directory -p -n 2>/dev/null) || mkdb=""
  src_c=$(printf '%s\n' "$mkdb" \
    | sed -n 's/^SRC_C[[:space:]]*[:?+]*=[[:space:]]*//p' \
    | tr ' ' '\n' | sed '/^$/d; s|^|kernel/|') || src_c=""
  src_s=$(printf '%s\n' "$mkdb" \
    | sed -n 's/^SRC_S[[:space:]]*[:?+]*=[[:space:]]*//p' \
    | tr ' ' '\n' | sed '/^$/d; s|^|kernel/|') || src_s=""
  if [ -z "$src_c" ]; then
    echo "FAIL: kernel module budget: SRC_C not derived from kernel/Makefile (fail closed)"
    return 1
  fi
  if [ -z "$src_s" ]; then
    echo "FAIL: kernel module budget: SRC_S not derived from kernel/Makefile (fail closed)"
    return 1
  fi
  # Fixed-string, whole-line exclusion of the generated blob; user.c is KEPT
  # (it is a bounded kernel TU, not a generated artifact).
  tus=$(printf '%s\n%s\n' "$src_c" "$src_s" | grep -vxF 'kernel/initrd_data.c') || true
  if [ -z "$tus" ]; then
    echo "FAIL: kernel module budget: no TUs derived from kernel/Makefile SRC_C/SRC_S (fail closed)"
    return 1
  fi
  # Per-TU size gate. A non-file token (wc fails) must fail RED with a clear
  # message, not abort the script with no FAIL line under `set -e`.
  if ! over=$(printf '%s\n' "$tus" | xargs wc -l 2>/dev/null | awk \
        -v umax="$USER_C_MAX" -v kmax="$KERNEL_TU_MAX" -v lmax="$LINUX_ABI_C_MAX" '
          $2 == "total" { next }
          { lim = ($2 == "kernel/user.c") ? umax              \
                  : ($2 == "kernel/linux_abi.c") ? lmax : kmax
            if ($1 + 0 > lim) printf "%s (%s > %s)\n", $2, $1, lim }'); then
    echo "FAIL: kernel module budget: derivation produced an unreadable entry (wc failed)"
    return 1
  fi
  if [ -n "$over" ]; then
    echo "FAIL: kernel module budget: $over"
    bad=1
  else
    echo "PASS: kernel module budget ($(printf '%s\n' "$tus" | wc -l) kernel TUs derived from SRC_C/SRC_S, all within caps)"
  fi
  kboot_n=$(wc -l < kernel/kboot.c)
  if [ "$kboot_n" -gt "$KBOOT_C_MAX" ]; then
    echo "FAIL: kboot budget ($kboot_n > $KBOOT_C_MAX)"
    bad=1
  else
    echo "PASS: kboot budget ($kboot_n <= $KBOOT_C_MAX)"
  fi
  return "$bad"
}
run_test kernel-module-budget kernel_line_budget
echo "[1g] v2 production gates (linker layout + user rodata ban)"
if [ -f kernel/build/moonlight.elf ]; then
  if python3 <<'PYEOF'
import re, subprocess, sys
secs = subprocess.run(['llvm-readelf', '-S', 'kernel/build/moonlight.elf'],
                      capture_output=True, text=True).stdout
syms = subprocess.run(['llvm-readelf', '-s', 'kernel/build/moonlight.elf'],
                      capture_output=True, text=True).stdout
def sym(name):
    m = re.search(r'([0-9a-f]+)\s+\d+ \w+ +\w+ +\w+ +\w+ +' + name + r'\b', syms)
    return int(m.group(1), 16)
bss, bend = sym('_bss'), sym('_bss_end')
bad = []
for line in secs.splitlines():
    # [Nr] Name Type Addr Off Size ES Flg ...
    m = re.match(r'\s*\[\s*\d+\]\s+(\S+)\s+(\S+)\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)\s+\S+\s+(\S+)', line)
    if not m:
        continue
    name, typ, addr, size, flags = m.group(1), m.group(2), int(m.group(3), 16), int(m.group(4), 16), m.group(5)
    if typ != 'PROGBITS' or 'A' not in flags or addr == 0 or size == 0:
        continue
    if addr < bend and addr + size > bss:
        bad.append(name)
if bad:
    print('FAIL: PROGBITS inside [_bss,_bss_end):', bad)
    sys.exit(1)
print('linker gate: no PROGBITS in BSS-clear range (_bss=%x _bss_end=%x)' % (bss, bend))
PYEOF
  then
    : # gate passed (prints its own success line)
  else
    echo "FAIL: kernel linker gate"
    FAILED=$((FAILED + 1))
  fi
  clang --target=riscv64-unknown-elf -march=rv64imac -mabi=lp64 -O2 -ffreestanding \
    -nostdlib -fno-builtin -mcmodel=medany -mno-relax -Wall \
    -I$(clang --print-resource-dir)/include -c kernel/user.c -o /tmp/user_check.o 2>/dev/null
  if llvm-readelf -S /tmp/user_check.o | grep -q "rodata"; then
    echo "FAIL: user.c emits .rodata (U-mode would fault reading U=0 literals)"
    FAILED=$((FAILED + 1))
  else
    echo "kernel gate: user.c has no .rodata (immediates-only holds)"
  fi
else
  echo "SKIP: gates (kernel/build/moonlight.elf not built)"
fi
ISABELLE_STATUS="SKIP"
CHERI_STATUS="SKIP"
# §1h — sanitizer pass (plan 5.2). The banners in test_frames.c/test_elf.c
# already claimed the gate built them with ASan/UBSan; it did not. Keep this
# as a separate instrumented stage so a finding is labelled as such, and use
# -fno-sanitize-recover=all so UBSan aborts instead of printing and carrying
# on. -O1 keeps the instrumented builds and runs bounded (test_elf's mutation
# fuzz is the slowest at ~5 s).
echo "[1h] host tests under ASan+UBSan"
SAN_FLAGS=(-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
SAN_ELF_ARGS=""
for san_elf in userspace/build/*.elf; do
  [ -e "$san_elf" ] || continue
  case "$san_elf" in
    # linux_demo.elf is the rv64 demo's own program, and the -x86_64 build is
    # a NATIVE x86_64 host binary (host-x86_64 target). Neither is an rv64
    # user image the kernel loader accepts, so neither belongs in this sweep.
    userspace/build/linux_demo.elf|userspace/build/linux_demo-x86_64.elf) continue ;;
  esac
  SAN_ELF_ARGS="$SAN_ELF_ARGS $san_elf"
done
run_test test_frames_san bash -c "gcc ${SAN_FLAGS[*]} $SHIPINC -o /tmp/test_frames_san tests/test_frames.c 2>&1 && /tmp/test_frames_san"
run_test test_frame_copy_san bash -c "gcc ${SAN_FLAGS[*]} -o /tmp/test_frame_copy_san tests/test_frame_copy.c 2>&1 && /tmp/test_frame_copy_san"
run_test test_elf_san bash -c "gcc ${SAN_FLAGS[*]} $SHIPINC -o /tmp/test_elf_san tests/test_elf.c 2>&1 && /tmp/test_elf_san$SAN_ELF_ARGS"
run_test test_moonsh_busybox_san bash -c "gcc ${SAN_FLAGS[*]} -no-pie -o /tmp/test_moonsh_san tests/test_moonsh_busybox.c 2>&1 && /tmp/test_moonsh_san"
run_test test_shell_feed_san bash -c "gcc ${SAN_FLAGS[*]} -no-pie -o /tmp/test_shell_feed_san tests/test_shell_feed.c 2>&1 && /tmp/test_shell_feed_san"
run_test test_shell_readline_san bash -c "gcc ${SAN_FLAGS[*]} -I userspace/include -o /tmp/test_shell_readline_san tests/test_shell_readline.c 2>&1 && /tmp/test_shell_readline_san"
run_test test_shell_power_san bash -c "gcc ${SAN_FLAGS[*]} -no-pie -o /tmp/test_shell_power_san tests/test_shell_power.c 2>&1 && /tmp/test_shell_power_san"
run_test test_ipc_production_san bash -c "gcc ${SAN_FLAGS[*]} -o /tmp/test_ipc_production_san tests/test_ipc_production.c kernel/ipc_deadlock.c kernel/kernel_monitor.c 2>&1 && /tmp/test_ipc_production_san"
run_test test_service_bounds_san bash -c "gcc ${SAN_FLAGS[*]} -I userspace/include -I userspace/console -I userspace/tty -I userspace/abi -o /tmp/test_service_bounds_san tests/test_service_bounds.c userspace/console/console.c userspace/tty/tty.c 2>&1 && ASAN_OPTIONS=detect_leaks=0 /tmp/test_service_bounds_san"
run_test fuzz_ipc_syscalls_san bash -c "gcc ${SAN_FLAGS[*]} -O2 -o /tmp/fuzz_ipc_syscalls_san tests/fuzz_ipc_syscalls.c 2>&1 && /tmp/fuzz_ipc_syscalls_san"
run_test fuzz_dns_san bash -c "gcc ${SAN_FLAGS[*]} -O2 -o /tmp/fuzz_dns_san tests/fuzz_dns.c 2>&1 && /tmp/fuzz_dns_san"
run_test fuzz_net_rx_san bash -c "gcc ${SAN_FLAGS[*]} $SHIPINC -o /tmp/fuzz_net_rx_san tests/fuzz_net_rx.c 2>&1 && timeout 240 /tmp/fuzz_net_rx_san"
run_test fuzz_dhcp_san bash -c "gcc ${SAN_FLAGS[*]} $SHIPINC -o /tmp/fuzz_dhcp_san tests/fuzz_dhcp.c 2>&1 && timeout 240 /tmp/fuzz_dhcp_san"
run_test fuzz_shell_feed_san bash -c "gcc ${SAN_FLAGS[*]} -no-pie -o /tmp/fuzz_shell_feed_san tests/fuzz_shell_feed.c 2>&1 && timeout 240 /tmp/fuzz_shell_feed_san"
# §1i — clang static analysis (plan 5.2). Analyzes every SRC_C TU with the
# kernel's own freestanding target/flags so the checker sees what the build
# sees. The generated initrd_data.c blob is skipped (no logic). The analyzer
# exits 0 even when it reports, so findings are detected from the diagnostics;
# -o /dev/null avoids .plist litter in the repo root.
echo "[1i] clang static analysis (kernel SRC_C)"
if ! command -v clang >/dev/null 2>&1; then
  echo "SKIP: clang static analysis (clang absent)"
else
  ANALYZE_FLAGS=(--target=riscv64-unknown-elf -march=rv64imac -mabi=lp64 -O2
                 -ffreestanding -nostdlib -fno-builtin -mcmodel=medany -mno-relax
                 -Wall -Wextra -I"$(clang --print-resource-dir)/include"
                 -fno-stack-protector -Wno-int-to-pointer-cast
                 -Wno-pointer-to-int-cast -fno-delete-null-pointer-checks
                 -fwrapv -fno-strict-aliasing -fno-strict-overflow)
  KSRC_C="$(sed -n 's/^SRC_C = //p' kernel/Makefile)"
  if [ -z "$KSRC_C" ]; then
    echo "FAIL: static analysis: SRC_C not found in kernel/Makefile (fail closed)"
    FAILED=$((FAILED + 1))
  else
    analyze_bad=0
    analyze_n=0
    for kf in $KSRC_C; do
      if [ "$kf" = "initrd_data.c" ]; then continue; fi
      analyze_n=$((analyze_n + 1))
      if ! analyze_out="$(clang --analyze -o /dev/null "${ANALYZE_FLAGS[@]}" \
                            -I kernel -I userspace/abi "kernel/$kf" 2>&1)"; then
        analyze_bad=1
      fi
      if printf '%s\n' "$analyze_out" | grep -qE '(warning|error):'; then
        echo "FAIL: static analysis: kernel/$kf"
        printf '%s\n' "$analyze_out" | grep -E '(warning|error):' | head -5 | sed 's/^/  /'
        analyze_bad=1
      fi
    done
    if [ "$analyze_bad" -eq 0 ]; then
      echo "PASS: static analysis ($analyze_n kernel TUs, no findings)"
    else
      FAILED=$((FAILED + 1))
    fi
  fi
fi
echo "[2/4] Isabelle/HOL proofs (requires Isabelle2025-2 + l4v)"
echo "[2a/4] model/C constant bridge (R5.1)"
# The "refined C implementation" claim needs a machine check: every model
# bound must equal the C macro it mirrors. This is a text check, so it runs
# even when Isabelle is absent. Keep both sides in the table below.
if python3 - <<'MODEL_CONST_PY'
import re
import sys
from pathlib import Path

def isa_const(path, name):
    txt = Path(path).read_text()
    pat = (r'definition\s+' + re.escape(name) + r'\s*::\s*nat\s+where\s*\n?\s*"'
           + re.escape(name) + r'\s*=\s*(\d+)"')
    m = re.search(pat, txt)
    if not m:
        print(f"FAIL: model constants: {path} has no definition {name}")
        sys.exit(1)
    return int(m.group(1))

def c_const(paths, name):
    for p in paths:
        m = re.search(r'#define\s+' + re.escape(name) + r'\b\s+(\d+)', Path(p).read_text())
        if m:
            return int(m.group(1))
    print(f"FAIL: model constants: C macro {name} not found")
    sys.exit(1)

checks = [
    ("kernel/isabelle/V2_A.thy", "max_threads", ["kernel/kinternal.h"], "NTHREADS"),
    ("kernel/isabelle/V2_C.thy", "max_msg_len", ["kernel/ipc.h"], "V2_MSG_MAX"),
    ("kernel/isabelle/V2_C.thy", "max_ipc_q", ["kernel/ipc.h"], "V2_IPC_Q"),
    ("kernel/isabelle/V2_C.thy", "max_eps", ["kernel/ipc.h"], "V2_NEP"),
    ("kernel/isabelle/V2_D.thy", "max_frames", ["kernel/caps.h"], "V2_FRAMES_MAX"),
    ("kernel/isabelle/V2_D.thy", "max_slots", ["kernel/caps.h"], "V2_CAP_SLOTS"),
    ("kernel/isabelle/Qubes_A.thy", "max_pending", ["kernel/qube.h"], "V2_PENDING_MAX"),
    ("kernel/isabelle/Qubes_A.thy", "max_audit", ["kernel/qube.h"], "V2_AUDIT_MAX"),
    ("kernel/isabelle/Qubes_B.thy", "c_max_qubes", ["kernel/qube.h"], "V2_QUBES_MAX"),
    ("kernel/isabelle/Qubes_B.thy", "c_max_policy", ["kernel/qube.h"], "V2_POLICY_MAX"),
    ("kernel/isabelle/Qubes_B.thy", "c_max_pending", ["kernel/qube.h"], "V2_PENDING_MAX"),
]

bad = 0
for theory, const, headers, macro in checks:
    model = isa_const(theory, const)
    impl = c_const(headers, macro)
    if model != impl:
        print(f"FAIL: model constants: {theory} {const}={model} != {macro}={impl}")
        bad += 1
sys.exit(1 if bad else 0)
MODEL_CONST_PY
then
  echo "model constants: PASS (11 Isabelle constants match C macros)"
else
  echo "FAIL: model/C constant drift (R5.1)"
  ISABELLE_STATUS="FAIL"
fi
if command -v isabelle &>/dev/null; then
  if isabelle build -D kernel/isabelle -v; then
    ISABELLE_STATUS="PASS"
  else
    ISABELLE_STATUS="FAIL"
    echo "FAIL: isabelle build failed"
  fi
  echo "[2b/4] v2 anti-vacuity gate (no True-defined invariants, no sorry)"
  if grep -rn "sorry\|axiomatization\|quick_and_dirty\|oops" kernel/isabelle/; then
    ISABELLE_STATUS="FAIL"
    echo "FAIL: v2 spec contains sorry/axioms"
  elif grep -rn "equiv> True" kernel/isabelle/*.thy; then
    ISABELLE_STATUS="FAIL"
    echo "FAIL: v2 spec contains True-defined invariant (vacuous)"
  else
    echo "v2 anti-vacuity: PASS"
  fi
else
  echo "SKIP — isabelle not installed, proofs NOT checked (install Isabelle2025-2 to verify)"
  ISABELLE_STATUS="SKIP (NOT CHECKED)"
fi
echo "[3/4] CHERI build"
if command -v riscv64-unknown-elf-clang &>/dev/null; then
  if make -C kernel clean && CC=riscv64-unknown-elf-clang make -C kernel -j; then
    CHERI_STATUS="PASS (CHERI toolchain)"
  else
    CHERI_STATUS="FAIL"
  fi
else
  echo "SKIP — CHERI toolchain not found (riscv64-unknown-elf-clang missing), stock clang build covers this instead"
  if make -C kernel clean && make -C kernel -j; then
    echo "stock kernel build: PASS"
    CHERI_STATUS="PASS (STOCK)"
  else
    echo "FAIL: stock kernel build failed"
    CHERI_STATUS="FAIL"
  fi
fi
echo "[4/4] QEMU smoke (v2 S-mode kernel under OpenSBI)"
QEMU_STATUS="SKIP"
if [ -f kernel/build/moonlight.elf ]; then
  QEMU=$(command -v qemu-system-riscv64 || command -v /tmp/qb2/qemu-system-riscv64 || echo "")
  if [ -n "$QEMU" ] && [ -x "$QEMU" ]; then
    # FDE block disk (Task 4): 256M raw image owned by the cryptblk ELF
    # (mirrors tools/run_qemu.sh DISK_ARGS). Created once, persists
    # across runs: first-ever boot formats it, later boots reuse it.
    DISK="kernel/build/moonlight-disk.img"
    if [ ! -f "$DISK" ]; then
      if command -v qemu-img >/dev/null 2>&1; then
        qemu-img create -f raw "$DISK" 256M
      else
        truncate -s 256M "$DISK"
      fi
    fi
    # S4c input devices: virtio-keyboard/mouse over MMIO. Attached even
    # headless (-nographic feeds them no keys, but the dev-18 transports
    # enumerate so kernel discovery + the userspace probe run). A monitor
    # socket is opened too, so the smoke can DRIVE the keyboard with `sendkey`
    # after boot and assert the whole input path delivered it (below): the
    # virtio-input queues are live under -display none, so this needs no
    # windowed/VNC display (see run_qemu.sh for the interactive path).
    V2MON=/tmp/v2_qemu_mon.sock
    rm -f "$V2MON"
    $QEMU -M virt -m 32M -nographic -bios default -kernel kernel/build/moonlight.elf \
      -device virtio-net-device,netdev=n0 -netdev user,id=n0 -device virtio-rng-device \
      -global virtio-mmio.force-legacy=off -drive file=$DISK,format=raw,if=none,id=hd0 \
      -device virtio-blk-device,drive=hd0 -device bochs-display -device virtio-keyboard-device \
      -device virtio-mouse-device -monitor unix:$V2MON,server,nowait > /tmp/v2_qemu.log 2>&1 &
    QPID=$!
    # Wait for the boot to reach steady state or a bounded ceiling. Three
    # terminal events are proven before exiting:
    #   (1) the R1.1 cross-thread probe resolved — the kernel fault
    #       ("[fault] tcb=7 ...") when isolation holds, or the userspace
    #       success marker when it does not;
    #   (2) cryptblk's boot demo resolved, which runs AFTER that probe:
    #       "CRYPT: rw ok" on success, or "CRYPT: demo fail" when a block
    #       request aborted the demo (the service then stays live but denies
    #       crypto ops). Without (2) the kill below races the demo and the
    #       "CRYPT: rw ok" pin could never pass; and
    #   (3) the shell reached its interactive prompt, so the live-key
    #       injection below can never type into a half-booted system.
    # Polling explicit conditions (not a fixed sleep) exits as soon as they
    # are met, so the common path stays fast while a loaded host gets real
    # headroom instead of flaking on an arbitrary ceiling.
    for _ in $(seq 1 60); do
      faulted=0
      grep -qF "[fault] tcb=7 cause=" /tmp/v2_qemu.log 2>/dev/null && faulted=1
      grep -qF "XREAD: tid=7 read tid=0 stack" /tmp/v2_qemu.log 2>/dev/null && faulted=1
      settled=0
      grep -qF "CRYPT: rw ok" /tmp/v2_qemu.log 2>/dev/null && settled=1
      # Normal idle now prints the IDLE marker; the loud dump is reserved for
      # a genuine deadlock (no thread parked in WAIT).
      grep -qF "IDLE: all threads waiting" /tmp/v2_qemu.log 2>/dev/null && settled=1
      grep -qF "no runnable left" /tmp/v2_qemu.log 2>/dev/null && settled=1
      shellup=0
      grep -qF "SHELL: moonsh prompt up" /tmp/v2_qemu.log 2>/dev/null && shellup=1
      if [ "$faulted" = 1 ] && [ "$settled" = 1 ] && [ "$shellup" = 1 ]; then break; fi
      if ! kill -0 $QPID 2>/dev/null; then break; fi
      sleep 0.5
    done
    # Live-key pin (S4c): drive the virtio-keyboard exactly as a user would,
    # through the QEMU monitor, and prove the WHOLE input path delivered it
    # (virtio-input -> gui -> console -> tty -> shell). This is the only way to
    # exercise the device under -nographic. It is the end-to-end assertion for
    # the DMA window's chain publishing: the input device pops one descriptor
    # per event and ROLLS A WHOLE SYN_REPORT BATCH BACK unless every event has
    # a buffer, so a window that admits only one outstanding chain silently
    # loses every keystroke here (no marker below). python3 already backs the
    # §1g gates, so the pin is only skipped on a host that lacks it.
    INPUT_INJECTED=0
    POWER_EXITED=0
    if [ -S "$V2MON" ] && command -v python3 >/dev/null 2>&1; then
      INPUT_INJECTED=1
      python3 - "$V2MON" <<'PYEOF' >/dev/null 2>&1 || true
import socket, sys, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.settimeout(0.5)
def cmd(c):
    s.sendall((c + "\n").encode())
    out = b""
    deadline = time.time() + 3
    while time.time() < deadline:
        try:
            chunk = s.recv(65536)
        except Exception:
            if out:
                break
            continue
        if not chunk:
            break
        out += chunk
        if out.rstrip().endswith(b"(qemu)"):
            break
    return out
cmd("")
PYEOF
      # The net compartment's boot probes (DHCP/DNS/ICMP) run concurrently with
      # the shell, so wait (bounded) for the last one before injecting input:
      # otherwise a slow probe could still be in flight when the marker
      # assertions below run. Bounded at 10s; a missing marker is still a FAIL.
      for _ in $(seq 1 40); do
        grep -qE '^NET: ping [0-9]' /tmp/v2_qemu.log 2>/dev/null && break
        sleep 0.25
      done
      python3 - "$V2MON" <<'PYEOF' >/dev/null 2>&1 || true
import socket, sys, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.settimeout(0.5)
def cmd(c):
    s.sendall((c + "\n").encode())
    out = b""
    deadline = time.time() + 3
    while time.time() < deadline:
        try:
            chunk = s.recv(65536)
        except Exception:
            if out:
                break
            continue
        if not chunk:
            break
        out += chunk
        if out.rstrip().endswith(b"(qemu)"):
            break
    return out
cmd("")
for k in ("h", "e", "l", "p", "ret"):
    cmd("sendkey %s" % k)
PYEOF
      # Bounded wait for the shell to consume the injected "help\n" (the tty
      # logs the reader it woke, with the line length).
      for _ in $(seq 1 20); do
        grep -qF "TTY: waking reader tid=1" /tmp/v2_qemu.log 2>/dev/null && break
        sleep 0.3
      done
      # Wait for help output to drain all the way to the UART before typing
      # the next command. The shell prints the prompt BEFORE it blocks on
      # read, and console writes are FIFO, so a second "moonsh> " on the
      # serial line proves every help line is already mirrored. Without this
      # wait the kernel's POWER line interleaves into the last help line and
      # the whole-line assertion below reads "reset the machinPOWER: ...".
      for _ in $(seq 1 40); do
        [ "$(grep -acF 'moonsh> ' /tmp/v2_qemu.log 2>/dev/null)" -ge 2 ] && break
        sleep 0.25
      done
      # Linux-ABI END-TO-END pin: type `linux` at the live prompt. The shell
      # issues V2_INVOKE(LINUX_SPAWN) for initrd index 5, the kernel tags the
      # child LINUX_PERSONALITY, and the demo - which knows only Linux rv64
      # syscall numbers, no MoonlightOS header at all - writes its markers
      # through the translator. The assertions below run on the markers, so a
      # personality that stopped translating shows up as a missing line, not a
      # silent pass.
      python3 - "$V2MON" <<'PYEOF' >/dev/null 2>&1 || true
import socket, sys, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.settimeout(0.5)
def cmd(c):
    s.sendall((c + "\n").encode())
    out = b""
    deadline = time.time() + 3
    while time.time() < deadline:
        try:
            chunk = s.recv(65536)
        except Exception:
            if out:
                break
            continue
        if not chunk:
            break
        out += chunk
        if out.rstrip().endswith(b"(qemu)"):
            break
    return out
cmd("")
for k in ("l", "i", "n", "u", "x", "ret"):
    cmd("sendkey %s" % k)
PYEOF
      for _ in $(seq 1 40); do
        grep -qF "LINUX: exit" /tmp/v2_qemu.log 2>/dev/null && break
        sleep 0.25
      done
      # Machine-lifecycle END-TO-END pin: type `poweroff` at the live prompt.
      # The shell reaches the kernel's V2_POWER syscall, which logs "POWER:
      # shutdown requested" and issues SBI SRST; OpenSBI's generic platform
      # turns that into a finisher write, so QEMU shuts down and the process
      # exits on its own (the kill below becomes a no-op). The LOG line alone
      # is not proof - it prints BEFORE the ecall - so the exit itself is the
      # assertion (POWER_EXITED below). Reboot shares this exact SRST path
      # (differing only in the reset type pinned by test_power_sbi); it is not
      # booted here because a reset would restart the guest in a loop without
      # -no-reboot.
      python3 - "$V2MON" <<'PYEOF' >/dev/null 2>&1 || true
import socket, sys, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.settimeout(0.5)
def cmd(c):
    s.sendall((c + "\n").encode())
    out = b""
    deadline = time.time() + 3
    while time.time() < deadline:
        try:
            chunk = s.recv(65536)
        except Exception:
            if out:
                break
            continue
        if not chunk:
            break
        out += chunk
        if out.rstrip().endswith(b"(qemu)"):
            break
    return out
cmd("")
for k in ("p", "o", "w", "e", "r", "o", "f", "f", "ret"):
    cmd("sendkey %s" % k)
PYEOF
      for _ in $(seq 1 40); do
        kill -0 $QPID 2>/dev/null || break
        sleep 0.25
      done
      if kill -0 $QPID 2>/dev/null; then
        echo "v2 smoke: FAIL (poweroff did not halt QEMU)"
      else
        POWER_EXITED=1
      fi
    fi
    kill -9 $QPID 2>/dev/null || true
    wait $QPID 2>/dev/null || true
    # Strip NULs and CR: the SBI/QEMU serial path emits CRLF, so an exact
    # whole-line (-x) assertion would otherwise fail on the trailing \r
    # rather than on the kernel's real line content. Normalising here keeps
    # -x honest: it matches the line as the kernel printed it.
    V2LOG=$(cat /tmp/v2_qemu.log 2>/dev/null | tr -d '\0\r')
    # Fail closed: every missing marker flips the gate to FAIL (a smoke
    # that only prints FAIL lines but reports PASS proves nothing).
    QEMU_FAIL=0
    # Production microkernel gates (all services in qube 0; the retired
    # qube-demo set — B00pn/A10pg, QREXEC/FW/NET/VAULT/CRYPT, MMIO-leaf
    # asserts, FILL/COMPOSE — no longer exists, so gating it would fail
    # on phantom markers).
    # Anchored markers: -F is a fixed-string match (no regex-metacharacter or
    # substring surprise). -x is added ONLY where the marker is verified to be
    # a COMPLETE line as emitted. Five markers are legitimately a fragment of
    # a longer line and stay substring-anchored on purpose:
    #   "satp Sv39 on"         <- "v2: satp Sv39 on, U-bit split ..."
    #   "entering U-mode"      <- "v2: entering U-mode"
    #   "DU: vpn0 mirrored"    <- "DU: vpn0 mirrored 2/2"
    #   "GUI: Bochs VGA found" <- "GUI: Bochs VGA found (dev=...)"
    #   "POWER: shutdown requested" is printed by the kernel while the
    #     shell/console may still be mirroring the typed command, so its line
    #     can carry a leading echo fragment. Only sys_power() emits it.
    # Every other marker below is a whole line (verified against the kernel
    # kputs/u_puts emitters), so -x is exact and cannot match a substring.
    grep -qF "satp Sv39 on" <<<"$V2LOG" && echo "v2 smoke: satp on" || { echo "v2 smoke: FAIL (no satp)"; QEMU_FAIL=1; }
    # K9: the trap-stack guard page must be unmapped, not silently adjacent.
    grep -qxF "K9: trap guard unmapped" <<<"$V2LOG" && echo "v2 smoke: K9 trap guard" || { echo "v2 smoke: FAIL (trap guard missing/BAD)"; QEMU_FAIL=1; }
    grep -qF "entering U-mode" <<<"$V2LOG" && echo "v2 smoke: U-mode entry" || { echo "v2 smoke: FAIL (no U entry)"; QEMU_FAIL=1; }
    grep -qxF "INPUT: kbd found" <<<"$V2LOG" && echo "v2 smoke: input kbd" || { echo "v2 smoke: FAIL (no input kbd)"; QEMU_FAIL=1; }
    grep -qxF "INPUT: mouse found" <<<"$V2LOG" && echo "v2 smoke: input mouse" || { echo "v2 smoke: FAIL (no input mouse)"; QEMU_FAIL=1; }
    grep -qxF "GUI: bochs 800x600x32" <<<"$V2LOG" && echo "v2 smoke: bochs mode" || { echo "v2 smoke: FAIL (no bochs mode)"; QEMU_FAIL=1; }
    # R1.2 per-device MMIO: vm_wire_device_leaves maps exactly one page per
    # owner and asserts the five discovered indices are pairwise distinct.
    # The positive marker must be present; the fail-closed ALIAS marker must
    # be absent (it appears when two owners would share a device page, and
    # the kernel then maps zero pages everywhere).
    grep -qxF "DEVMMIO: owner pages distinct" <<<"$V2LOG" && echo "v2 smoke: R1.2 owner pages distinct" || { echo "v2 smoke: FAIL (no R1.2 distinct marker)"; QEMU_FAIL=1; }
    if grep -qxF "DEVMMIO: owner pages ALIAS" <<<"$V2LOG"; then
      echo "v2 smoke: FAIL (R1.2 owner pages ALIAS present — two owners share a device page)"
      QEMU_FAIL=1
    else
      echo "v2 smoke: R1.2 owner pages alias absent"
    fi
    grep -qxF "[spawn] mem_server ELF ok" <<<"$V2LOG" && echo "v2 smoke: mem spawn" || { echo "v2 smoke: FAIL (no mem spawn)"; QEMU_FAIL=1; }
    grep -qxF "[spawn] shell ELF ok" <<<"$V2LOG" && echo "v2 smoke: shell spawn" || { echo "v2 smoke: FAIL (no shell spawn)"; QEMU_FAIL=1; }
    grep -qxF "[spawn] console ELF ok" <<<"$V2LOG" && echo "v2 smoke: console spawn" || { echo "v2 smoke: FAIL (no console spawn)"; QEMU_FAIL=1; }
    grep -qxF "[spawn] tty ELF ok" <<<"$V2LOG" && echo "v2 smoke: tty spawn" || { echo "v2 smoke: FAIL (no tty spawn)"; QEMU_FAIL=1; }
    grep -qxF "[spawn] vault ELF ok" <<<"$V2LOG" && echo "v2 smoke: vault spawn" || { echo "v2 smoke: FAIL (no vault spawn)"; QEMU_FAIL=1; }
    grep -qxF "[spawn] cryptblk ELF ok" <<<"$V2LOG" && echo "v2 smoke: cryptblk spawn" || { echo "v2 smoke: FAIL (no cryptblk spawn)"; QEMU_FAIL=1; }
    grep -qxF "[spawn] gui ELF ok" <<<"$V2LOG" && echo "v2 smoke: gui spawn" || { echo "v2 smoke: FAIL (no gui spawn)"; QEMU_FAIL=1; }
    grep -qxF "[spawn] net ELF ok" <<<"$V2LOG" && echo "v2 smoke: net spawn" || { echo "v2 smoke: FAIL (no net spawn)"; QEMU_FAIL=1; }
    grep -qxF "Services: mem+console+tty+vault+cryptblk+gui+net up" <<<"$V2LOG" && echo "v2 smoke: services up" || { echo "v2 smoke: FAIL (no services up)"; QEMU_FAIL=1; }
    # Network compartment (tid 6): the whole IP stack runs in U-mode over the
    # kernel DMA window. The boot probes are real round-trips through QEMU's
    # user-mode backend, not self-reported state: DHCP needs an OFFER+ACK,
    # DNS an A-record answer, ping an echo reply, TCP a SYN-ACK. The RPC
    # client (shell `net`/`ping`) is pinned by the host tests.
    grep -qxF "NET: up" <<<"$V2LOG" && echo "v2 smoke: net up" || { echo "v2 smoke: FAIL (net service did not start)"; QEMU_FAIL=1; }
    grep -qxF "NET: link up" <<<"$V2LOG" && echo "v2 smoke: net link up" || { echo "v2 smoke: FAIL (no net link)"; QEMU_FAIL=1; }
    grep -qxF "NET: tx ok" <<<"$V2LOG" && echo "v2 smoke: net tx" || { echo "v2 smoke: FAIL (no net tx completion)"; QEMU_FAIL=1; }
    # An IPv4 address or an explicit error, not a bare prefix: the probes print
    # "NET: dhcp <ip>" / "NET: dns err=<code>", so a lease/resolution is what
    # the gate asserts. TCP is deliberately not gated at boot (the user-net
    # backend does not answer host-loopback SYNs); test_tcp pins the machine.
    grep -qE '^NET: dhcp [0-9]' <<<"$V2LOG" && echo "v2 smoke: net dhcp lease" || { echo "v2 smoke: FAIL (no DHCP lease)"; QEMU_FAIL=1; }
    grep -qE '^NET: dns [0-9]' <<<"$V2LOG" && echo "v2 smoke: net dns" || { echo "v2 smoke: FAIL (DNS did not resolve)"; QEMU_FAIL=1; }
    grep -qE '^NET: ping [0-9]' <<<"$V2LOG" && echo "v2 smoke: net ping" || { echo "v2 smoke: FAIL (ICMP echo did not return)"; QEMU_FAIL=1; }
    grep -qxF "MEM-SRV" <<<"$V2LOG" && echo "v2 smoke: MEM-SRV userspace" || { echo "v2 smoke: FAIL (no MEM-SRV)"; QEMU_FAIL=1; }
    grep -qF "DU: vpn0 mirrored" <<<"$V2LOG" && echo "v2 smoke: DU real-frame proof" || { echo "v2 smoke: FAIL (no DU)"; QEMU_FAIL=1; }
    grep -qxF "NP" <<<"$V2LOG" && echo "v2 smoke: NP negative-passed" || { echo "v2 smoke: FAIL (no NP)"; QEMU_FAIL=1; }
    # Retired: "[sched] exited 7" can no longer print (klog is silenced at
    # boot-complete and no production path exits thread 7). Gating it
    # would fail forever; the liveness gate below covers scheduler health.
    grep -qF "GUI: Bochs VGA found" <<<"$V2LOG" && echo "v2 smoke: vga bind" || { echo "v2 smoke: FAIL (no vga bind)"; QEMU_FAIL=1; }
    grep -qxF "GUI: framebuffer initialised" <<<"$V2LOG" && echo "v2 smoke: fb init" || { echo "v2 smoke: FAIL (no fb init)"; QEMU_FAIL=1; }
    grep -qxF "GUI: keyboard ready" <<<"$V2LOG" && echo "v2 smoke: kbd ready" || { echo "v2 smoke: FAIL (no kbd ready)"; QEMU_FAIL=1; }
    grep -qxF "GUI: mouse ready" <<<"$V2LOG" && echo "v2 smoke: mouse ready" || { echo "v2 smoke: FAIL (no mouse ready)"; QEMU_FAIL=1; }
    # S4d compositor: the display server composites into the RAM terminal
    # surface and presents the frame, then the boot demo's two client windows
    # reach it through WM_CREATE/WM_FILL/WM_TEXT + COMPOSE. "composed ok"
    # is only printed by the COMPOSE RPC after the server accepted every
    # earlier demo call (the demo parks marker-free on any denial).
    grep -qxF "GUI: desktop ready" <<<"$V2LOG" && echo "v2 smoke: desktop present" || { echo "v2 smoke: FAIL (no desktop present)"; QEMU_FAIL=1; }
    grep -qxF "GUI: composed ok" <<<"$V2LOG" && echo "v2 smoke: composed ok" || { echo "v2 smoke: FAIL (no compositor demo)"; QEMU_FAIL=1; }
    # S4c live-key END-TO-END pin: the injected keystrokes reached userspace
    # (gui consumed a key EVENT and logged it) AND were consumed by the shell
    # (the tty woke tid=1 for the typed line). Both markers are absent if the
    # input device never accepted a buffer batch — the pre-fix window admitted
    # only ONE outstanding chain, so the device rolled every SYN_REPORT batch
    # back and the shell never saw a keystroke.
    if [ "$INPUT_INJECTED" = 1 ]; then
      grep -qxF "GUI: KEY" <<<"$V2LOG" && echo "v2 smoke: live key event (gui)" || { echo "v2 smoke: FAIL (no key event reached the gui)"; QEMU_FAIL=1; }
      grep -qF "TTY: waking reader tid=1" <<<"$V2LOG" && echo "v2 smoke: typed line reached the shell" || { echo "v2 smoke: FAIL (typed line never reached the shell)"; QEMU_FAIL=1; }
      # Machine lifecycle: the typed `poweroff` reached the kernel (V2_POWER)
      # AND the machine actually halted (SBI SRST -> QEMU exit). The marker is
      # substring-anchored because it shares the serial line with userspace
      # echo (documented in the marker rules above).
      grep -qF "POWER: shutdown requested" <<<"$V2LOG" && echo "v2 smoke: poweroff reached the kernel" || { echo "v2 smoke: FAIL (poweroff never reached the kernel)"; QEMU_FAIL=1; }
      if [ "$POWER_EXITED" = 1 ]; then
        echo "v2 smoke: poweroff halted the machine (SBI SRST)"
      else
        echo "v2 smoke: FAIL (machine still running after poweroff)"
        QEMU_FAIL=1
      fi
    else
      echo "SKIP: live-key pin (no QEMU monitor socket or python3)"
    fi
    # Retired: "SHELL: thread 1 starting" was a phantom gate (721f9c7) - repo-wide
    # history shows no C source ever printed it, so gating it failed forever.
    # Shell liveness is covered by "[spawn] shell ELF ok" + the live-IPC gate
    # below (tcb=1 proves thread 1 runs and sends within the window).
    # Liveness (not clean-park: the production system stays up serving
    # IPC — shell/tty traffic at the timeout proves the scheduler + IPC
    # plane are alive instead of wedged).
    # Per-service IPC liveness (R0.5): each IPC-serving service answered a
    # boot MSG_PING with MSG_PONG (the shell prober prints one whole line
    # per answer). This proves the service RUNS and SERVES IPC; the
    # "[spawn] ... ELF ok" markers above only prove it LOADED.
    #   Covered positively: mem_server (2), console (3), tty (4), vault (8),
    #   cryptblk (9). cryptblk reaches its service loop now that R1.9/S10
    #   places it in qube 7 (vault qube 6) and the prober drains all five
    #   expected replies (userspace/sh/shell_tty.c).
    #   gui (tid 10) now serves GUI_RPC_* calls (create/fill/text/raise/
    #   compose), so its liveness is pinned by the compositor markers above
    #   and by the boot demo's R_OK-guarded call chain.
    #
    #   The LIVE pin alone is not sufficient to catch a cryptblk that dies
    #   during its boot seam: if the vault's R_DENY raced ahead of the prober's
    #   ping, a parked cryptblk would still have answered that ping from inside
    #   crypt_get_seed before parking. The "CRYPT: rw ok" pin below closes that
    #   ordering hole — it can only print after a real read+write round-trip
    #   through the kernel DMA window following a successful seed handoff.
    grep -qxF "LIVE: tid=2 ok" <<<"$V2LOG" && echo "v2 smoke: live mem_server" || { echo "v2 smoke: FAIL (mem_server not live)"; QEMU_FAIL=1; }
    grep -qxF "LIVE: tid=3 ok" <<<"$V2LOG" && echo "v2 smoke: live console" || { echo "v2 smoke: FAIL (console not live)"; QEMU_FAIL=1; }
    grep -qxF "LIVE: tid=4 ok" <<<"$V2LOG" && echo "v2 smoke: live tty" || { echo "v2 smoke: FAIL (tty not live)"; QEMU_FAIL=1; }
    grep -qxF "LIVE: tid=8 ok" <<<"$V2LOG" && echo "v2 smoke: live vault" || { echo "v2 smoke: FAIL (vault not live)"; QEMU_FAIL=1; }
    # R1.9 / S10 fixed: cryptblk (9) is placed in qube 7 (vault in qube 6 — the
    # two qubes its seed handoff's equality checks require) and now reaches its
    # service loop, so this is a positive liveness assertion. The prober pings
    # 9 too and drains all five replies, so the marker is deterministic.
    grep -qxF "LIVE: tid=9 ok" <<<"$V2LOG" && echo "v2 smoke: live cryptblk" || { echo "v2 smoke: FAIL (cryptblk not live — S10)"; QEMU_FAIL=1; }
    # R3.1 / S1: cryptblk accepted the vault's full four-word seed reply.
    # Before the fix the vault answered one word (R_OK) and cryptblk folded
    # request constants into the KEK; that shape prints no marker because
    # crypt_get_seed now rejects any reply shorter than four words.
    grep -qxF "CRYPT: seed 4w" <<<"$V2LOG" && echo "v2 smoke: cryptblk seed handoff (4 words)" || { echo "v2 smoke: FAIL (vault seed handoff is not four words — R3.1/S1)"; QEMU_FAIL=1; }
    # cryptblk functional pin (R1.4/R1.9): a completed volume read+write proves
    # the whole seam — vault seed handoff, then a descriptor chain submitted
    # through V2_INV_DMA_SUBMIT and drained from the kernel-owned used ring.
    # "CRYPT: rw ok" prints only on that success path, so a demo that aborts
    # (any block-request error) OR a submit the kernel's window validator
    # rejects (R1.4) fails here even if the service answered the boot ping.
    # Cold and warm disks both reach it.
    grep -qxF "CRYPT: rw ok" <<<"$V2LOG" && echo "v2 smoke: cryptblk rw round-trip" || { echo "v2 smoke: FAIL (no cryptblk read/write round-trip)"; QEMU_FAIL=1; }
    # Fail closed on the demo's own abort marker. A failed block request now
    # degrades to a live, deny-only crypto service instead of parking (so the
    # shell prompt still comes up), which means "CRYPT: rw ok" alone is the
    # only failure signal unless this line is checked explicitly.
    if grep -qxF "CRYPT: demo fail" <<<"$V2LOG"; then
      echo "v2 smoke: FAIL (CRYPT: demo fail present — cryptblk aborted its demo)"
      QEMU_FAIL=1
    fi
    grep -qxF "[ipc] send tcb=1 -> 4" <<<"$V2LOG" && echo "v2 smoke: shell->tty live IPC" || { echo "v2 smoke: FAIL (no live IPC)"; QEMU_FAIL=1; }
    # Positive shell liveness: tid 1 reached its interactive prompt loop. The
    # prompt text renders only to the GUI framebuffer, so the shell emits this
    # serial line (userspace/sh/shell_tty.c). Before the R1.1 probe moved to
    # the kernel scratch thread (tid 7) the shell parked at boot and this line
    # never appeared.
    grep -qxF "SHELL: moonsh prompt up" <<<"$V2LOG" && echo "v2 smoke: shell prompt live" || { echo "v2 smoke: FAIL (shell never reached its prompt)"; QEMU_FAIL=1; }
    # Console->UART mirror: the interactive banner goes TTY -> console service
    # -> MSG_CONSOLE_PUTS, never through the shell's direct V2_PUTC markers.
    # On a serial/tty0 boot the console service mirrors the active console to
    # the UART, so this text is what a user typing there actually reads. A
    # regression that drops the mirror leaves the shell blind on serial even
    # though every other marker above still passes.
    # Match a short unique fragment ("moonsh 0.3" appears nowhere else) rather
    # than the whole line: the kernel klog can interleave with a mirrored run
    # at a byte boundary ("...CRYPT: seed...").
    grep -qF "moonsh 0.3" <<<"$V2LOG" && echo "v2 smoke: console serial mirror" || { echo "v2 smoke: FAIL (console output never reached the UART)"; QEMU_FAIL=1; }
    # R4.2 end-to-end: the shell fetched the kernel snapshot through
    # V2_INV_SYSINFO. This is the data path ps/mem/ipc now print, so a broken
    # ABI, a refused access check or a bad copy-out fails here instead of
    # only showing up as empty output at the prompt.
    # Linux ABI personality (kernel/linux_abi.c): a thread tagged by
    # V2_INV_LINUX_SPAWN ran a program written against Linux syscall numbers.
    # The write marker proves the translator read the user buffer on the fd-1
    # path; the exit marker comes from the kernel because a dead thread cannot
    # print. enosys proves an untranslated number reports -ENOSYS instead of
    # hanging or being silently skipped.
    #
    # Fragment match (-qF, not -qxF) is deliberate: the shell's own
    # "linux: spawned ..." line can land at a byte boundary inside one of the
    # demo's lines (seen as "linux: spawned tLINUX: yield ok"). The same race
    # is why the console-mirror check above matches a fragment. Making these
    # exact would fail intermittently on a healthy system.
    grep -qF "LINUX: hello from the linux ABI" <<<"$V2LOG" && echo "v2 smoke: linux ABI write" || { echo "v2 smoke: FAIL (linux write never reached the console)"; QEMU_FAIL=1; }
    grep -qF "LINUX: getpid ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI getpid" || { echo "v2 smoke: FAIL (linux getpid)"; QEMU_FAIL=1; }
    # The demo's own words: brk(0) must report the loader's break and a grow
    # request must map real, writable pages ("brk grow FAIL" on refusal).
    grep -qF "LINUX: brk grow ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI brk" || { echo "v2 smoke: FAIL (linux brk semantics)"; QEMU_FAIL=1; }
    # The startup shim: the numbers libc issues before main(). Each marker is
    # the demo's own verdict, not a "the kernel returned something" check -
    # uname compares sysname/machine, mprotect checks 0 vs -ENOMEM, signals
    # check SIG_IGN accepted and a real handler refused.
    grep -qF "LINUX: startup shim ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI startup shim" || { echo "v2 smoke: FAIL (set_tid_address/set_robust_list/rt_sigprocmask/euid)"; QEMU_FAIL=1; }
    grep -qF "LINUX: uname ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI uname" || { echo "v2 smoke: FAIL (uname sysname/machine)"; QEMU_FAIL=1; }
    grep -qF "LINUX: mprotect ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI mprotect" || { echo "v2 smoke: FAIL (mprotect mapped vs unmapped)"; QEMU_FAIL=1; }
    grep -qF "LINUX: signals ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI signals" || { echo "v2 smoke: FAIL (sigaction SIG_IGN vs handler)"; QEMU_FAIL=1; }
    # Time: MONOTONIC answered from the scheduler's own counter (the demo checks
    # the ns arithmetic and the 100 ns resolution), REALTIME refused without
    # touching the caller's buffer.
    grep -qF "LINUX: clock ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI clock" || { echo "v2 smoke: FAIL (clock_gettime MONOTONIC/REALTIME)"; QEMU_FAIL=1; }
    grep -qF "LINUX: yield ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI yield" || { echo "v2 smoke: FAIL (sched_yield)"; QEMU_FAIL=1; }
    # Limits: the reported numbers are the kernel's real bounds (the demo checks
    # NOFILE and AS), and a set attempt must be refused with -EPERM.
    grep -qF "LINUX: rlimit ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI rlimits" || { echo "v2 smoke: FAIL (prlimit64 real bounds / -EPERM on set)"; QEMU_FAIL=1; }
    # A gap must be announced once, with its number: that line is how a real
    # binary gets ported, and "once" is what keeps the log dmesg-like.
    grep -qF "LINUX: unimplemented syscall 278" <<<"$V2LOG" && echo "v2 smoke: linux ABI unimplemented diagnostic" || { echo "v2 smoke: FAIL (no unimplemented-syscall line for getrandom)"; QEMU_FAIL=1; }
    if [ "$(grep -cF "LINUX: unimplemented syscall 278" <<<"$V2LOG")" -gt 1 ]; then
      echo "v2 smoke: FAIL (unimplemented-syscall line repeated - not deduplicated)"
      QEMU_FAIL=1
    fi
    grep -qF "LINUX: enosys ok" <<<"$V2LOG" && echo "v2 smoke: linux ABI enosys" || { echo "v2 smoke: FAIL (unknown number did not return -ENOSYS)"; QEMU_FAIL=1; }
    grep -qF "LINUX: exit 0" <<<"$V2LOG" && echo "v2 smoke: linux ABI exit" || { echo "v2 smoke: FAIL (linux program did not exit 0)"; QEMU_FAIL=1; }
    grep -qxF "SYSINFO: ok" <<<"$V2LOG" && echo "v2 smoke: introspection snapshot" || { echo "v2 smoke: FAIL (SYSINFO snapshot not delivered — R4.2)"; QEMU_FAIL=1; }
    if grep -qxF "SYSINFO: FAIL" <<<"$V2LOG"; then
      echo "v2 smoke: FAIL (SYSINFO: FAIL present — kernel refused the snapshot)"
      QEMU_FAIL=1
    fi
    # R1.1 private per-thread stacks. Three-way pin:
    #   (1) the boot check pins tid 0's window at the region base, so the
    #       probe target below is really another thread's stack (not
    #       unmapped-everywhere memory, which would fault vacuously);
    #   (2) tid 7's cross-read of that VA MUST fault (the kernel retires tid 7,
    #       the throwaway U-mode scratch thread that runs test_cap_thread, and
    #       logs "[fault] tcb=7 ...") — proof the hardware walk has no leaf.
    #       The probe is NOT tid 1 (the shell) so its trap cannot park the
    #       shell before its prompt;
    #   (3) the userspace success marker MUST be absent — if it appears, tid 0's
    #       stack was reachable from tid 7 and isolation regressed.
    grep -qxF "XREAD: tid=0 stack base ok" <<<"$V2LOG" && echo "v2 smoke: R1.1 tid0 stack base" || { echo "v2 smoke: FAIL (tid0 stack not at region base; probe would be vacuous)"; QEMU_FAIL=1; }
    # The REAL authored layout must register cleanly (no overlap, no
    # out-of-region window): kernel/user.c registers all 11 tids and kboot.c
    # logs this whole line from the aggregate result, so the gate pins the
    # authored layout rather than only tid 0.
    grep -qxF "XREAD: ustack layout ok" <<<"$V2LOG" && echo "v2 smoke: R1.1 layout registers clean" || { echo "v2 smoke: FAIL (ustack layout registration rejected: overlap/out-of-region)"; QEMU_FAIL=1; }
    if grep -qxF "XREAD: ustack layout BAD" <<<"$V2LOG"; then
      echo "v2 smoke: FAIL (ustack layout BAD marker present)"
      QEMU_FAIL=1
    fi
    # tid 7's cross-read of tid 0's stack base MUST fault. Pin BOTH the tid-7
    # fault AND its address (0x81000000), so an unrelated tid-7 fault cannot
    # satisfy the pin.
    if grep -F "[fault] tcb=7 cause=" <<<"$V2LOG" | grep -F "addr=0000000081000000" >/dev/null; then
      echo "v2 smoke: R1.1 cross-thread read faulted (tid7 @0x81000000)"
    else
      echo "v2 smoke: FAIL (no tid-7 fault at addr=0x81000000; per-thread stacks not enforced)"
      QEMU_FAIL=1
    fi
    if grep -qxF "XREAD: tid=7 read tid=0 stack" <<<"$V2LOG"; then
      echo "v2 smoke: FAIL (tid7 read tid0 stack — per-thread stacks NOT isolated)"
      QEMU_FAIL=1
    else
      echo "v2 smoke: R1.1 cross-thread read absent"
    fi
    if [ "$QEMU_FAIL" = "0" ]; then
      QEMU_STATUS="PASS"
    else
      QEMU_STATUS="FAIL"
      echo "FAIL: QEMU smoke missing markers (see above)"
    fi
  else
    echo "SKIP: QEMU not found"
    QEMU_STATUS="SKIP"
  fi
else
  # REACHED with no ELF after both build stages ran. clang is present for the
  # §1f build and §3 rebuilds from clean, so absence means the kernel build was
  # attempted and failed — the QEMU smoke could not run and must be a hard
  # failure, NOT a benign "SKIP" (a silent SKIP is what let an earlier
  # stale-ELF boot slip through). Only a genuinely clang-less host (build
  # skipped, PARTIAL) may SKIP here.
  if command -v clang &>/dev/null; then
    echo "FAIL: kernel/build/moonlight.elf not found after build (QEMU smoke could not run)"
    QEMU_STATUS="FAIL"
  else
    echo "SKIP: kernel/build/moonlight.elf not found (clang absent; kernel build skipped)"
    QEMU_STATUS="SKIP"
  fi
fi
# Negative-boot checks (only meaningful once the positive boot passed):
# degraded/absent hardware must fail loudly or degrade honestly, never
# print readiness markers for services that are not live.
if [ "$QEMU_STATUS" = "PASS" ]; then
  echo "[4b] negative boots (RAM floor, absent rng)"
  # 24M: below the fixed-map floor (0x82000000); kernel must park with
  # the RAMFLOOR FAIL marker instead of faulting obscurely in paging.
  timeout 20 "$QEMU" -M virt -m 24M -nographic -bios default \
    -kernel kernel/build/moonlight.elf > /tmp/v2_neg_ram.log 2>&1 || true
  if grep -qa "RAMFLOOR: FAIL" /tmp/v2_neg_ram.log; then
    echo "v2 negative: PASS (24M RAM floor parks loud)"
  else
    echo "v2 negative: FAIL (24M boot did not park with RAMFLOOR: FAIL)"
    FAILED=$((FAILED + 1))
  fi
  # No virtio-rng: vault bind must fail closed (zero page) and park
  # BEFORE its ready markers; the rest of the boot still comes up.
  timeout 30 "$QEMU" -M virt -m 32M -nographic -bios default \
    -kernel kernel/build/moonlight.elf \
    -device virtio-net-device,netdev=n0 -netdev user,id=n0 \
    -global virtio-mmio.force-legacy=off \
    -drive file=$DISK,format=raw,if=none,id=hd0 \
    -device virtio-blk-device,drive=hd0 -device bochs-display \
    -device virtio-keyboard-device -device virtio-mouse-device \
    > /tmp/v2_neg_rng.log 2>&1 || true
  if grep -qa "Services:" /tmp/v2_neg_rng.log && ! grep -qa "RNG: up" /tmp/v2_neg_rng.log; then
    echo "v2 negative: PASS (absent rng: boot up, vault parked without RNG: up)"
  else
    echo "v2 negative: FAIL (absent rng: Services present=$(grep -qac 'Services:' /tmp/v2_neg_rng.log), RNG-up present=$(grep -qac 'RNG: up' /tmp/v2_neg_rng.log))"
    FAILED=$((FAILED + 1))
  fi
  # SMP: secondary harts come online via HSM under the BKL (online
  # handshake is the gate). Poll for the markers (multi-hart OpenSBI
  # init time varies wildly under runner load). One retry: the smp2
  # boot race (pre-existing, tracked separately) flakes occasionally;
  # two consecutive failures still fail the gate.
  SMP_OK=0
  for _attempt in 1 2; do
    # -serial file: (NOT -nographic stdout): QEMU 8.2's stdio chardev
    # wedges at the OpenSBI banner under -smp 2 (log stalls at 2206B,
    # kernel markers never reach the file - reproduced in Docker).
    # The file chardev writes directly and cannot starve.
    rm -f /tmp/v2_smp2.log
    "$QEMU" -M virt -m 32M -smp 2 -display none -serial file:/tmp/v2_smp2.log -bios default \
      -kernel kernel/build/moonlight.elf \
      -device virtio-net-device,netdev=n0 -netdev user,id=n0 \
      -global virtio-mmio.force-legacy=off \
      -drive file=$DISK,format=raw,if=none,id=hd0 \
      -device virtio-blk-device,drive=hd0 -device bochs-display \
      -device virtio-keyboard-device -device virtio-mouse-device \
      &
    SMPPID=$!
    for _ in $(seq 1 120); do
      grep -qa "SMP: 2 harts online" /tmp/v2_smp2.log 2>/dev/null && grep -qa "Services:" /tmp/v2_smp2.log 2>/dev/null && break
      sleep 1
    done
    kill $SMPPID 2>/dev/null || true
    wait $SMPPID 2>/dev/null || true
    if grep -qa "SMP: 2 harts online" /tmp/v2_smp2.log && grep -qa "Services:" /tmp/v2_smp2.log; then
      SMP_OK=1
      break
    fi
    echo "v2 smp: attempt $_attempt missed markers (retrying once)"
  done
  if [ "$SMP_OK" = "1" ]; then
    echo "v2 smp: PASS (2 harts online, services up)"
  else
    echo "v2 smp: FAIL (expected 'SMP: 2 harts online' + Services:)"
    echo "--- smp boot log tail ---"
    tail -20 /tmp/v2_smp2.log 2>/dev/null || true
    echo "--- end smp boot log ---"
    FAILED=$((FAILED + 1))
  fi
fi
if [ "$FAILED" -ne 0 ]; then
  echo "FAILED=$FAILED"
  echo "=== verify done: FAIL ($FAILED failing check(s)) ==="
  exit 1
fi
# A failed proof session or kernel build is a failure, not a partial run.
# Missing toolchains leave the *_STATUS as "SKIP"/"PASS (STOCK)" (PARTIAL,
# exit 0); only an actual "FAIL" turns the gate red.
if [ "$ISABELLE_STATUS" = "FAIL" ] || [ "$CHERI_STATUS" = "FAIL" ]; then
  echo "=== verify done: FAIL (Isabelle proofs or kernel build failed) ==="
  exit 1
fi
echo "=== verify summary ==="
echo "Isabelle proofs: $ISABELLE_STATUS"
echo "Kernel build: $CHERI_STATUS"
echo "QEMU smoke: $QEMU_STATUS"
if [ "$QEMU_STATUS" = "FAIL" ]; then
  echo "=== verify done: FAIL (QEMU smoke missing markers) ==="
  exit 1
fi
if [ "$ISABELLE_STATUS" = "PASS" ] && [ "$CHERI_STATUS" = "PASS (CHERI toolchain)" ]; then
  echo "=== verify done: FULL PASS (proofs and CHERI checked) ==="
  exit 0
else
  echo "=== verify done: PARTIAL (some checks were SKIPPED - see above, NOT a full PASS) ==="
  if [ "$ISABELLE_STATUS" != "PASS" ]; then
    echo "NOTE: isabelle proofs were NOT checked - run with Isabelle2025-2 installed for full verification"
  fi
  if [ "$CHERI_STATUS" != "PASS (CHERI toolchain)" ]; then
    echo "NOTE: CHERI toolchain was NOT found (stock clang used) - install riscv64-unknown-elf-clang for full verification"
  fi
  exit 0
fi