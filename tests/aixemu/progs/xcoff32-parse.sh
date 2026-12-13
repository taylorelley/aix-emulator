#!/usr/bin/env bash
# aixemu 32-bit XCOFF parse-path unit test.
#
# Builds the hand-built-XCOFF32 fixture parser test (tests/aixemu/progs/xcoff32-parse.c,
# which unity-includes aixemu/xcoff.c) as a freestanding powerpc64-linux program and
# runs it under qemu-ppc64 -- the same target and runtime as the loader itself.
#
# Exit 0 = every parse check passed (GREEN); non-zero = a check failed or the
# parser rejected the 32-bit module (RED: "not a 64-bit XCOFF module", exit 127).
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
qemu=${AIXEMU_QEMU:-$root/build/qemu-aix/dist/bin/qemu-ppc64}
ld="$root/build/toolchain-linux/bin/powerpc64-linux-gnu-ld"
[[ -x "$qemu" ]] || { echo "SKIP xcoff32-parse ($qemu missing)"; exit 0; }
[[ -x "$ld" ]] || { echo "SKIP xcoff32-parse ($ld missing; run tools/build-binutils-linux.sh)"; exit 0; }

work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
cf=(--target=powerpc64-linux-gnu -mabi=elfv1 -mcpu=power8 -O2 -g -ffreestanding -fno-builtin
    -fno-stack-protector -fno-pic -Wall -Wextra -Wno-unused-parameter -Werror=implicit-function-declaration)

clang "${cf[@]}" -I"$root/aixemu" -c "$root/tests/aixemu/progs/xcoff32-parse.c" -o "$work/parse.o"
clang "${cf[@]}" -I"$root/aixemu" -c "$root/tests/aixemu/progs/xcoff32-entry.S"  -o "$work/entry.o"
clang "${cf[@]}" -I"$root/aixemu" -c "$root/aixemu/rt.c"                         -o "$work/rt.o"
"$ld" -static -e _start -Ttext-segment=0x40000000000 \
  "$work/entry.o" "$work/parse.o" "$work/rt.o" -o "$work/xcoff32-parse"

"$qemu" -B 0x100000000000 "$work/xcoff32-parse"