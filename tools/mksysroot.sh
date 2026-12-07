#!/usr/bin/env bash
# Assemble the OPEN sysroot into build/sysroot from sources in sysroot/.
#   tools/mksysroot.sh
#
# Contents (64-bit only for now):
#   usr/lib/crt0_64.o, crti_64.o   built from sysroot/crt/*.c
#   usr/lib/<archive>               for each sysroot/libs/<archive>/:
#                                     <member>.exports -> link-only stub shared member
#                                     <member>.c       -> static member
#   usr/lib/libgcc.a, libgcc_s.a    empty until compiler-rt builtins are built
#   usr/lib/libm.a                  empty until an open libm is built (AIX libm is static)
#   usr/include                     tools/mkheaders.sh (musl headers adapted to AIX)
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/sysroot"
out="$root/build/sysroot"
tc="$root/build/toolchain/bin/powerpc-ibm-aix7.2"
cc=(clang --target=powerpc64-ibm-aix -O1 -c)

rm -rf "$out"
mkdir -p "$out/usr/lib" "$out/usr/include" "$out/.work"

for f in "$src"/crt/*.c; do
  "${cc[@]}" "$f" -o "$out/usr/lib/$(basename "${f%.c}").o"
done

for dir in "$src"/libs/*/; do
  archive=$(basename "$dir")
  work="$out/.work/$archive"
  mkdir -p "$work"
  members=()
  for exp in "$dir"*.exports; do
    [[ -e "$exp" ]] || continue
    member=$(basename "${exp%.exports}")
    python3 -I "$root/tools/mkstub.py" "$exp" "$work/$member" --ld "$tc-ld" >/dev/null
    members+=("$work/$member")
  done
  for c in "$dir"*.c; do
    [[ -e "$c" ]] || continue
    member=$(basename "${c%.c}").o
    "${cc[@]}" -ffreestanding "$c" -o "$work/$member"
    members+=("$work/$member")
  done
  # Main shared members (shr*.o) first, as in AIX archives: member order decides
  # the order of import modules recorded in linked programs.
  mapfile -t members < <(printf '%s\n' "${members[@]}" | awk -F/ '{print ($NF ~ /^shr/ ? 0 : 1) "\t" $0}' | sort | cut -f2)
  "$tc-ar" -X64 rc "$out/usr/lib/$archive" "${members[@]}"
  echo "  $archive: $(cd "$work" && ls | tr '\n' ' ')"
done

for lib in libgcc libgcc_s libm; do   # placeholders until open builds exist
  [[ -e "$out/usr/lib/$lib.a" ]] || "$tc-ar" -X64 rc "$out/usr/lib/$lib.a"
done

rm -rf "$out/.work"
"$root/tools/mkheaders.sh" "$out/usr/include" >/dev/null 2>&1   # musl + AIX overlay + facts
echo "open sysroot: $out"
