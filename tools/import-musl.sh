#!/usr/bin/env bash
# Import pristine musl headers into third_party/musl (MIT; see COPYRIGHT there).
# AIX adaptations are committed on top of this import, so `git diff` against the
# import commit shows every change. Pinned by version and sha256.
#   tools/import-musl.sh
set -euo pipefail

ver=1.2.6
sha=d585fd3b613c66151fc3249e8ed44f77020cb5e6c1e635a616d3f9f82460512a
root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/build/src"
dst="$root/third_party/musl"
mkdir -p "$src"

tgz="$src/musl-$ver.tar.gz"
[[ -s "$tgz" ]] || curl -sSfL -o "$tgz" "https://musl.libc.org/releases/musl-$ver.tar.gz"
echo "$sha  $tgz" | sha256sum -c --quiet
rm -rf "$src/musl-$ver" && tar xzf "$tgz" -C "$src"
m="$src/musl-$ver"

rm -rf "$dst"
mkdir -p "$dst/arch"
cp -a "$m/include" "$dst/include"
cp -a "$m/arch/generic" "$dst/arch/generic"
cp -a "$m/arch/powerpc64" "$dst/arch/powerpc64"   # closest musl arch: big-endian-capable LP64 PowerPC
cp -a "$m/arch/powerpc" "$dst/arch/powerpc"       # 32-bit counterpart (M5): reference for the aix32 arch layer
mkdir -p "$dst/tools" && cp "$m/tools/mkalltypes.sed" "$dst/tools/"
cp "$m/COPYRIGHT" "$m/VERSION" "$dst/"
# Sources needed for libm (src/math, its internal headers, powerpc64 overrides).
mkdir -p "$dst/src"
cp -a "$m/src/math" "$m/src/complex" "$m/src/internal" "$m/src/include" "$dst/src/"
find "$dst/src/math" -mindepth 1 -maxdepth 1 -type d ! -name powerpc64 -exec rm -rf {} +
find "$dst/arch" -type f ! -path '*/bits/*' ! -name '*.h' -delete   # drop asm/syscall arch code
find "$dst/arch" -type d -empty -delete
echo "musl $ver headers -> $dst ($(find "$dst" -type f | wc -l) files)"
