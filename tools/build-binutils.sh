#!/usr/bin/env bash
# Build GNU binutils targeting AIX (XCOFF32 + XCOFF64) into build/toolchain.
# Pinned by version and sha256.
#   tools/build-binutils.sh [VERSION]
set -euo pipefail

ver=${1:-2.47}
# sha256 of each supported binutils-$ver.tar.xz, from the GNU release
# announcement (2.47: lists.gnu.org/archive/html/info-gnu/2026-07/msg00006.html).
# A version is only built once its hash is pinned here.
declare -A shas=([2.47]=154ab23b60070e8f27013c22977f1129425d67d1e8acd6e13010e617811e4cff)
sha=${shas[$ver]:-}
[[ -n $sha ]] || { echo "binutils $ver has no pinned sha256 (supported: ${!shas[*]}); add one first" >&2; exit 1; }
root=$(cd "$(dirname "$0")/.." && pwd)
b="$root/build"
mkdir -p "$b/src" "$b/binutils-aix"

tarball="$b/src/binutils-$ver.tar.xz"
[[ -s "$tarball" ]] || curl -sSfL -o "$tarball" "https://ftp.gnu.org/gnu/binutils/binutils-$ver.tar.xz"
if ! echo "$sha  $tarball" | sha256sum -c --quiet; then
  rm -f "$tarball"   # so a rerun downloads afresh
  rm -rf "$b/src/binutils-$ver"   # and does not reuse a stale extraction
  echo "binutils-$ver.tar.xz does not match the pinned sha256; deleted it, rerun to download again" >&2
  exit 1
fi
[[ -d "$b/src/binutils-$ver" ]] || tar xf "$tarball" -C "$b/src"

# aixkit patches (tools/patches/binutils-*.patch), applied once.
for p in "$root"/tools/patches/binutils-*.patch; do
  [[ -e "$p" ]] || continue
  if patch -d "$b/src/binutils-$ver" -p0 -R --dry-run -s -f < "$p" >/dev/null 2>&1; then
    continue                                   # already applied
  fi
  patch -d "$b/src/binutils-$ver" -p0 -s < "$p"
  echo "applied $(basename "$p")"
done

cd "$b/binutils-aix"
"../src/binutils-$ver/configure" --target=powerpc-ibm-aix7.2 --prefix="$b/toolchain" \
  --disable-gdb --disable-gdbserver --disable-sim --disable-gprofng \
  --disable-werror --disable-nls MAKEINFO=true > configure.log 2>&1
make -j"$(nproc)" MAKEINFO=true > make.log 2>&1 || { tail -30 make.log; exit 1; }
make install MAKEINFO=true > install.log 2>&1
ls "$b/toolchain/bin"
