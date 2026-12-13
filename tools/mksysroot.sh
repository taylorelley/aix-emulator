#!/usr/bin/env bash
# Assemble the OPEN sysroot into build/sysroot from sources in sysroot/.
#   tools/mksysroot.sh
#
# Contents:
#   usr/lib/crt0_64.o, crti_64.o   built from sysroot/crt/*.c
#   usr/lib/<archive>               for each sysroot/libs/<archive>/:
#                                     <member>.exports -> link-only stub shared member
#                                     <member>.c       -> static member
#   usr/lib/libgcc.a                LLVM compiler-rt builtins (tools/build-compiler-rt.sh); libgcc_s.a empty
#   usr/lib/libm.a                  static, from musl src/math (tools/build-libm.sh)
#   usr/include                     tools/mkheaders.sh 64-bit tree (musl headers adapted to AIX)
#   usr/include32                   tools/mkheaders.sh 32-bit tree (same sources, width-selected layouts)
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/sysroot"
out="$root/build/sysroot"
tc="$root/build/toolchain/bin/powerpc-ibm-aix7.2"
cc=(clang --target=powerpc64-ibm-aix -O1 -c)

rm -rf "$out"
mkdir -p "$out/usr/lib" "$out/usr/include" "$out/usr/include32" "$out/.work"

"$root/tools/mkheaders.sh" "$out/usr/include" "$out/usr/include32" >/dev/null 2>&1   # musl + AIX overlay + measured facts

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

"$root/tools/build-libm.sh" "$out/usr/lib/libm.a" | sed 's/^/  /'

"$root/tools/build-compiler-rt.sh" "$out" | sed 's/^/  /'   # libgcc.a = compiler-rt builtins

rm -rf "$out/.work"
echo "open sysroot: $out"
