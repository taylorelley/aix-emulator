#!/usr/bin/env bash
# Assemble AIX C headers into OUT (default build/sysroot/usr/include):
#   1. musl include/                         (third_party/musl, pristine)
#   2. musl arch/generic/bits, then arch/powerpc64/bits
#   3. sysroot/include-aix/                  (AIX overlay: our files and modified copies)
#      then sysroot/abi/macros.facts values applied to every #define
#   4. bits/alltypes.h generated with musl's mkalltypes.sed from the overlay's
#      bits/alltypes.h.in if present, else powerpc64's
#   tools/mkheaders.sh [OUT]
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
musl="$root/third_party/musl"
aix="$root/sysroot/include-aix"
out=${1:-$root/build/sysroot/usr/include}

rm -rf "$out"
mkdir -p "$out/bits"
cp -a "$musl/include/." "$out/"
cp -a "$musl/arch/generic/bits/." "$out/bits/"
cp -a "$musl/arch/powerpc64/bits/." "$out/bits/"
# Hand-written overlay files, then AIX values for musl's macros (measured facts),
# applied to the whole tree so overlay copies of musl headers get them too.
[[ -d "$aix" ]] && cp -a "$aix/." "$out/"
# AIX struct layouts replace musl's definitions (sysroot/include-aix/structs, not copied as headers).
rm -rf "$out/structs"
[[ -d "$aix/structs" ]] && python3 -I "$root/tools/structfacts.py" apply "$aix/structs" "$out"
facts="$root/sysroot/abi/macros.facts"
[[ -e "$facts" ]] && python3 -I "$root/tools/macrofacts.py" apply "$facts" "$out"

# AIX defines NULL as an integer constant (0) in C++, and AIX-targeted C++
# code relies on that (e.g. passing NULL as an integer); musl uses nullptr.
grep -rl '^#define NULL nullptr' "$out" | xargs -r sed -i 's|^#define NULL nullptr$|#define NULL 0L /* AIX: integer null in C++ (aixkit) */|'

# Remove declarations of functions AIX does not provide (include-aix/UNDECLARE).
[[ -e "$aix/UNDECLARE" ]] && python3 -I "$root/tools/undeclare.py" apply "$aix/UNDECLARE" "$out"
rm -f "$out/UNDECLARE"

# Drop Linux/glibc-only musl headers AIX does not have (include-aix/REMOVE).
if [[ -e "$aix/REMOVE" ]]; then
  grep -v '^#' "$aix/REMOVE" | while read -r h; do [[ -n "$h" ]] && rm -f "$out/$h"; done
  rm -f "$out/REMOVE"
fi

arch_in="$out/bits/alltypes.h.in"
sed -f "$musl/tools/mkalltypes.sed" "$arch_in" "$musl/include/alltypes.h.in" > "$out/bits/alltypes.h"
rm -f "$out"/bits/*.in "$out"/alltypes.h.in
echo "headers: $out ($(find "$out" -name '*.h' | wc -l) files)"
