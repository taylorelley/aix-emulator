#!/usr/bin/env bash
# Build a static libm.a for 64-bit AIX from musl's src/math (MIT), as on AIX
# where libm.a is a static archive. powerpc64 versions replace generic ones,
# as in musl's own build; plus src/complex and sysroot/libm (aixkit). Output: OUT (default build/sysroot/usr/lib/libm.a).
#   tools/build-libm.sh [OUT]
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
m="$root/third_party/musl"
out=${1:-$root/build/sysroot/usr/lib/libm.a}
work="$root/build/libm"
ar="$root/build/toolchain/bin/powerpc-ibm-aix7.2-ar"
rm -rf "$work"; mkdir -p "$work"

cflags=(--target=powerpc64-ibm-aix -O2 -std=c99 -ffreestanding -fno-builtin
        -D_GNU_SOURCE -isysroot "$root/build/sysroot"
        -I"$m/src/include" -I"$m/src/internal" -w
        -idirafter "$m/arch/powerpc64" -idirafter "$m/arch/generic")   # sysroot (AIX) bits win

srcs=()
for f in "$m"/src/math/*.c; do
  b=$(basename "$f")
  if [[ -e "$m/src/math/powerpc64/$b" ]]; then srcs+=("$m/src/math/powerpc64/$b"); else srcs+=("$f"); fi
done

# musl complex functions, and aixkit's own sources (fenv for AIX conventions).
srcs+=("$m"/src/complex/*.c "$root"/sysroot/libm/*.c)

printf '%s\n' "${srcs[@]}" | xargs -P "$(nproc)" -I{} sh -c \
  'clang "$@" -c "{}" -o "'"$work"'/$(basename "{}" .c).o"' _ "${cflags[@]}"

rm -f "$out"
"$ar" -X64 rcs "$out" "$work"/*.o
echo "libm: $out ($(ls "$work"/*.o | wc -l) objects)"
