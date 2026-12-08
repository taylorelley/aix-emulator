#!/usr/bin/env bash
# Build GNU binutils for powerpc64-linux-gnu (big-endian, ELFv1) into
# build/toolchain-linux. Used to link aixemu's loader, which runs under
# qemu-ppc64 (LLD cannot link ELFv1 function descriptors).
#   tools/build-binutils-linux.sh [VERSION]
set -euo pipefail
ver=${1:-2.47}
root=$(cd "$(dirname "$0")/.." && pwd)
b="$root/build"
tarball="$b/src/binutils-$ver.tar.xz"
[[ -s "$tarball" ]] || { mkdir -p "$b/src"; curl -sSfL -o "$tarball" "https://ftp.gnu.org/gnu/binutils/binutils-$ver.tar.xz"; }
[[ -d "$b/src/binutils-$ver" ]] || tar xf "$tarball" -C "$b/src"
mkdir -p "$b/binutils-linux" && cd "$b/binutils-linux"
"../src/binutils-$ver/configure" --target=powerpc64-linux-gnu --prefix="$b/toolchain-linux" \
  --disable-gdb --disable-gdbserver --disable-sim --disable-gprofng --disable-gold \
  --disable-werror --disable-nls MAKEINFO=true > configure.log 2>&1
make -j"$(nproc)" all-ld all-binutils all-gas MAKEINFO=true > make.log 2>&1 || { tail -30 make.log; exit 1; }
make install-ld install-binutils install-gas MAKEINFO=true > install.log 2>&1
"$b/toolchain-linux/bin/powerpc64-linux-gnu-ld" --version | head -1
