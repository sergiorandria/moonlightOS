#!/bin/bash
# regen-initrd-ci.sh - regenerate kernel/initrd_data.c with the CI toolchain.
#
# Why not just run tools/mkinitrd.sh locally? The S1e2 freshness gate
# byte-compares the committed blob against a regeneration from ELFs built
# in CI (ubuntu-24.04 + apt.llvm.org clang-23/lld-23, no zig). A blob
# packed from a local build differs in the native.elf slot (zig present
# locally, absent in CI) even when every clang-built ELF matches, and
# mkinitrd now strips .comment so the clang version string no longer
# diverges. This script reproduces the CI build in docker and leaves
# kernel/initrd_data.c exactly as CI's regeneration would produce it.
#
# Docker-local TLS note: apt in the stock ubuntu:24.04 image rejects
# apt.llvm.org's certificate chain ("revocation ... superseded"), while
# the GitHub runner verifies it fine. The verify-off apt options below
# are scoped to this throwaway container only; the committed workflow
# does not use them. Package versions are still signature-checked via
# the signed-by keyring.
set -euo pipefail
cd "$(dirname "$0")/.."

command -v docker >/dev/null 2>&1 || { echo "regen-initrd-ci: docker not found" >&2; exit 1; }

docker run --rm -v "$PWD:/work" -w /work ubuntu:24.04 bash -c '
set -e
A="-o Acquire::https::Verify-Peer=false -o Acquire::https::Verify-Host=false"
apt-get update $A -qq >/dev/null 2>&1
apt-get install -y -qq ca-certificates wget gpg make git python3 binutils xz-utils >/dev/null 2>&1
wget -qO /tmp/k.key https://apt.llvm.org/llvm-snapshot.gpg.key
gpg --dearmor -o /usr/share/keyrings/llvm-archive-keyring.gpg /tmp/k.key
echo "deb [signed-by=/usr/share/keyrings/llvm-archive-keyring.gpg] http://apt.llvm.org/noble/ llvm-toolchain-noble-23 main" > /etc/apt/sources.list.d/llvm-23.list
apt-get update $A -qq >/dev/null 2>&1
apt-get install -y $A -qq clang-23 lld-23 >/dev/null 2>&1
export PATH=/usr/lib/llvm-23/bin:$PATH
# Same pinned zig as .github/workflows/verify.yml (native.elf slot 11
# must byte-match the CI build; without zig the slot regenerates empty).
wget -qO /tmp/zig.tar.xz https://ziglang.org/download/0.14.0/zig-x86_64-linux-0.14.0.tar.xz
tar -xJf /tmp/zig.tar.xz -C /opt
export PATH=/opt/zig-x86_64-linux-0.14.0:$PATH
clang --version | head -1
zig version
rm -rf userspace/build
make -C userspace -j4 >/tmp/make.log 2>&1 || { tail -20 /tmp/make.log; exit 1; }
tools/mkinitrd.sh | tail -1
'

# Docker builds as root: clear the root-owned build tree so the host
# checkout stays usable (the blob itself is the only keeper).
docker run --rm -v "$PWD:/work" -w /work ubuntu:24.04 rm -rf userspace/build

echo "regen-initrd-ci: kernel/initrd_data.c regenerated with CI toolchain"
git diff --stat -- kernel/initrd_data.c kernel/initrd.h || true
