#!/usr/bin/env bash
# Build the AIX-capable QEMU fork (github.com/spuhpointer/qemu, branch
# aix73-papr; QEMU v11.1.3 + AIX fixes, GPL-2.0) locally into build/qemu-aix.
# Needed because stock QEMU's scsi-hd lacks the INQUIRY unique_id AIX's vdisk
# method reads (bytes 96..254), so AIX's MPIO path is lost after install and
# disk boot stops at LED 0554; the fork adds scsi-hd x-aix-vscsi-id=<ID>. It
# also fixes a vSCSI DMA offset overflow that corrupts 256 KiB transfers.
#
# Debian/Ubuntu build deps:
#   sudo apt install ninja-build libpixman-1-dev libslirp-dev libgnutls28-dev \
#        device-tree-compiler python3-tomli
#   vm/build-qemu.sh
set -euo pipefail

commit=0a73cf34f674bcca1b773794a6c6194363fbef3e
root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/build/qemu-aix"

if [[ ! -d "$src/.git" ]]; then
  git init -q "$src"
  git -C "$src" remote add origin https://github.com/spuhpointer/qemu.git
fi
if [[ "$(git -C "$src" rev-parse -q --verify HEAD 2>/dev/null)" != "$commit" ]]; then
  git -C "$src" fetch -q --depth 1 origin "$commit"
  git -C "$src" checkout -q --detach "$commit"
fi

JOBS=${JOBS:-$(nproc)} "$src/contrib/aix73/build-qemu.sh"
"$src/dist/bin/qemu-system-ppc64" --version | head -1
