#!/usr/bin/env bash
# aixemu 32-bit loader-relocation regression test.
#
# Builds the hand-built-XCOFF32 fixture relocation test (tests/aixemu/progs/
# xcoff32-reloc.c, which unity-includes aixemu/xcoff.c) as a freestanding
# powerpc64-linux program and runs it under qemu-ppc64 -- the same target and
# runtime as the loader itself. It exercises parse() -> map_module() ->
# relocate() over a 32-bit module whose loader relocations are entirely
# loader-appliable (R_POS / R_NEG / R_REF), asserting each is applied with the
# right sign, width and symndx convention.
#
# Exit 0 = every relocation check passed (GREEN); non-zero = a check failed or
# the relocator mis-applied a 32-bit loader relocation (RED).
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
qemu=${AIXEMU_QEMU:-$root/build/qemu-aix/dist/bin/qemu-ppc64}
ld="$root/build/toolchain-linux/bin/powerpc64-linux-gnu-ld"
[[ -x "$qemu" ]] || { echo "SKIP xcoff32-reloc ($qemu missing)"; exit 0; }
[[ -x "$ld" ]] || { echo "SKIP xcoff32-reloc ($ld missing; run tools/build-binutils-linux.sh)"; exit 0; }

work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
cf=(--target=powerpc64-linux-gnu -mabi=elfv1 -mcpu=power8 -O2 -g -ffreestanding -fno-builtin
    -fno-stack-protector -fno-pic -Wall -Wextra -Wno-unused-parameter -Werror=implicit-function-declaration)

clang "${cf[@]}" -I"$root/aixemu" -c "$root/tests/aixemu/progs/xcoff32-reloc.c"     -o "$work/reloc.o"
clang "${cf[@]}" -I"$root/aixemu" -c "$root/tests/aixemu/progs/xcoff32-reloc-entry.S" -o "$work/entry.o"
clang "${cf[@]}" -I"$root/aixemu" -c "$root/aixemu/rt.c"                             -o "$work/rt.o"
"$ld" -static -e _start -Ttext-segment=0x40000000000 \
  "$work/entry.o" "$work/reloc.o" "$work/rt.o" -o "$work/xcoff32-reloc"

"$qemu" -B 0x100000000000 "$work/xcoff32-reloc"
