#!/usr/bin/env bash
# Build the AIX-capable QEMU fork (github.com/spuhpointer/qemu, branch
# aix73-papr; QEMU v11.1.3 + AIX fixes, GPL-2.0) locally into
# build/qemu-aix/dist. vm/run.sh uses it automatically when present; the
# ppc64-linux-user target (qemu-ppc64) is the CPU for aixemu, and the
# ppc-linux-user target (qemu-ppc) is the CPU for aixemu32 (M5 32-bit
# guests: a 32-bit XCOFF guest runs under a 32-bit loader -- ruling 1).
#
# Why: stock QEMU's scsi-hd lacks the INQUIRY unique_id AIX's vdisk method
# reads (bytes 96..254), so AIX loses its MPIO path after install and disk boot
# stops at LED 0554. The fork adds scsi-hd x-aix-vscsi-id=<ID>, and fixes a
# vSCSI DMA offset overflow that corrupts 256 KiB transfers.
#
# No root needed: ninja/meson come from a local venv, and slirp/dtc fall back
# to QEMU's own subprojects when the system libraries are absent.
# Needs: git, a C toolchain, python3-venv, glib2 development files.
set -euo pipefail

commit=0a73cf34f674bcca1b773794a6c6194363fbef3e
root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/build/qemu-aix"
venv="$root/build/pyenv"

if [[ ! -d "$src/.git" ]]; then
  git init -q "$src"
  git -C "$src" remote add origin https://github.com/spuhpointer/qemu.git
fi
if [[ "$(git -C "$src" rev-parse -q --verify HEAD 2>/dev/null)" != "$commit" ]]; then
  git -C "$src" fetch -q --depth 1 origin "$commit"
  git -C "$src" checkout -q --detach "$commit"
fi

[[ -x "$venv/bin/ninja" ]] || { python3 -m venv "$venv"; "$venv/bin/pip" install -q ninja meson tomli; }
export PATH="$venv/bin:$PATH"

mkdir -p "$src/build"
cd "$src/build"
../configure --python="$venv/bin/python" --prefix="$src/dist" --target-list=ppc64-softmmu,ppc64-linux-user,ppc-linux-user \
  --enable-slirp --disable-gnutls --disable-pixman --enable-zstd \
  --disable-docs --disable-tools --disable-werror > ../configure.out
make -j"$(nproc)" install > ../make.out
"$src/dist/bin/qemu-system-ppc64" --version | head -1
"$src/dist/bin/qemu-ppc64" --version | head -1   # user-mode: used by aixemu
"$src/dist/bin/qemu-ppc" --version | head -1     # 32-bit user-mode: used by aixemu32
