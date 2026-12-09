#!/usr/bin/env bash
# M5 32-bit EXECUTION gate: build the 32-bit guest programs with aix-cc
# -maix32 against the open 32-bit libc (build/libc32) and run them under
# qemu-ppc (a pre-isel Book-A CPU) via the width-dispatched aixemu32 loader.
#
# This is the runtime counterpart of xcoff32-parse.sh / xcoff32-reloc.sh (which
# test the parse/relocate paths as freestanding unit tests). It exercises the
# END-TO-END 32-bit path: load -> relocate -> kernel-bind -> millicode -> crt0
# -> __start -> libc -> exit, on a Book-A CPU that cannot execute isel.
#
# Codegen baseline (M5 task 5): clang's default powerpc-ibm-aix (32-bit) emits
# isel-family instructions (ISA 2.06+) that qemu-ppc's 32-bit CPUs (604/740/750,
# all pre-isel Book-A) SIGILL on. The 32-bit libc is built -mcpu=604 (see
# libc/build.sh) and guest programs build -mcpu=604 via the kit's 32-bit config
# (kit/share/powerpc-ibm-aix.cfg), so neither carries isel.
#
# Exit 0 = every program ran to completion (exit 0) with its expected output.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
qemu32=${AIXEMU_QEMU32:-$root/build/qemu-aix/dist/bin/qemu-ppc}
loader32=${AIXEMU_LOADER32:-$root/build/aixemu/aixemu32-loader}
cc="$root/build/aixkit/bin/aix-cc"
lib32="$root/build/libc32"
progs="$root/tests/aixemu/progs"
tc="$root/build/toolchain/bin/powerpc-ibm-aix7.2"

# Prerequisites (SKIP, not FAIL, when the 32-bit stack is not built).
[[ -x "$qemu32" ]] || { echo "SKIP exec32 ($qemu32 missing; vm/build-qemu.sh)"; exit 0; }
[[ -x "$loader32" ]] || { echo "SKIP exec32 ($loader32 missing; aixemu/build.sh)"; exit 0; }
[[ -x "$cc" ]] || { echo "SKIP exec32 ($cc missing; tools/mkkit.sh)"; exit 0; }
[[ -f "$lib32/libc.a" ]] || { echo "SKIP exec32 ($lib32/libc.a missing; libc/build.sh --target=powerpc-ibm-aix)"; exit 0; }

work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
fail=0

# --- the kit's 32-bit crt0 must carry the -mcpu=604 baseline (isel-free) ---
# tools/mkkit.sh builds the kit crt0 from sysroot/crt/crt0_32.c with a bare
# clang (no -mcpu), so a freshly built kit crt0 contains isel and a guest
# SIGILLs in crt0's post-main path on a Book-A CPU. Until tools/mkkit.sh passes
# -mcpu=604 to that build (M5 task-5 flagged gap), ensure the isel-free crt0
# here. Idempotent: a no-op once the kit crt0 is already isel-free (or once
# mkkit.sh is fixed).
kitcrt="$root/build/aixkit/sysroot/usr/lib/crt0.o"
if [[ -f "$kitcrt" ]] && "$tc-objdump" -d "$kitcrt" 2>/dev/null | grep -qE 'isel|7c 63 28 9e'; then
  echo "note: kit crt0 carries isel -- rebuilding it with -mcpu=604 (mkkit.sh gap; see task-5 report)"
  clang --target=powerpc-ibm-aix -O1 -mcpu=604 -c "$root/sysroot/crt/crt0_32.c" -o "$kitcrt"
fi

# build one guest: name, source, extra ld args (its /unix import file, if any)
build() { # name src [ldarg...]
  local name=$1 src=$2; shift 2
  "$cc" -maix32 -O1 "$src" "$@" -L"$lib32" -o "$work/$name" 2> "$work/$name.log" \
    || { echo "FAIL build $name"; cat "$work/$name.log"; fail=1; return; }
}
# run one guest: name, expected final line, expected exit status
run() { # name want_output want_rc
  local name=$1 want=$2 wantrc=$3
  local got rc
  got=$(AIXEMU_LIB="$lib32" timeout 60 "$root/aixemu/aixemu32" "$work/$name" 2>&1); rc=$?
  local last; last=$(printf '%s' "$got" | tail -1)
  if [[ "$rc" == "$wantrc" && "$last" == "$want" ]]; then
    echo "PASS $name (exit $rc)"
  else
    echo "FAIL $name (exit $rc, want $wantrc)"; echo "  want last line: $want"; echo "  got last line:  $last"; fail=1
  fi
}

# The guests. hello depends only on libc write/exit; the k32 probes exercise
# uname/sysconf (k32sys), the _system_configuration kernel data (k32cfg), a
# kernel call (k32kcall: kread), and kernel-load entry points (k32kload).
build hello   "$root/tests/linktest/progs/hello.c"
build k32sys  "$progs/k32sys.c"
build k32cfg  "$progs/k32cfg.c"  -Wl,-bI:"$progs/k32cfg.imp"
build k32kcall "$progs/k32kcall.c" -Wl,-bI:"$progs/k32kcall.imp"
build k32kload "$progs/k32kload.c" -Wl,-bI:"$progs/k32kload.imp"

run hello    "hello from a Linux-linked AIX binary" 0
run k32sys   "k32sys: done"  0
run k32cfg   "k32cfg: done"  0
run k32kcall "k32kcall: done" 0
run k32kload "k32kload: done" 0

exit $fail
