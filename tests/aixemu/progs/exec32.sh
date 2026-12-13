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
# The KIT must be correct on its own -- this runner does not repair it. Two
# tools/mkkit.sh fixes make a fresh kit correct, and both are checked below so
# a stale kit FAILS loudly rather than being papered over:
#   1. the kit's 32-bit crt0 is built with the kit's own -mcpu= baseline (an
#      isel crt0 SIGILLs rc=132 in its post-main path on a Book-A CPU);
#   2. build/libc32/libc.a(shr.o) is installed into the kit sysroot, so a
#      -maix32 guest build resolves libc from the sysroot with no -L.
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

# --- the kit itself must be correct (verified, not self-healed) ---
kitcrt="$root/build/aixkit/sysroot/usr/lib/crt0.o"
kitlib="$root/build/aixkit/sysroot/usr/lib/libc.a"
# 1. isel-free 32-bit crt0. GNU objdump renders an isel in a linked XCOFF as
#    ".long 0x...", so match the mnemonic and the raw bytes of the two encodings
#    clang emits (iseleq r3,r3,r5 / isellt).
if "$tc-objdump" -d "$kitcrt" 2>/dev/null | grep -qE 'isel|7c 63 28 9e|7c 63 20 2e'; then
  echo "FAIL kit crt0 carries isel -- tools/mkkit.sh must build it with the kit's"
  echo "     -mcpu= baseline (re-run tools/mkkit.sh)"
  fail=1
fi
# 2. the 32-bit libc is IN the kit sysroot (both widths in one libc.a, as AIX
#    keeps them), so the guest builds below need no -L.
if ! "$tc-ar" t "$kitlib" 2>/dev/null | grep -qx shr.o; then
  echo "FAIL kit sysroot libc.a has no 32-bit shr.o -- tools/mkkit.sh must install"
  echo "     build/libc32/libc.a(shr.o) (re-run tools/mkkit.sh)"
  fail=1
fi

# build one guest: name, source, extra ld args (its /unix import file, if any)
# No -L: the kit sysroot carries libc.a(shr.o) (checked above), so the 32-bit
# libc resolves from the sysroot exactly as a real AIX build resolves it.
build() { # name src [ldarg...]
  local name=$1 src=$2; shift 2
  "$cc" -maix32 -O1 "$src" "$@" -o "$work/$name" 2> "$work/$name.log" \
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
build k32fs   "$progs/k32fs.c"
build k32sig  "$progs/k32sig.c"
build k32sa   "$progs/k32sa.c"  -Wl,-bI:"$progs/k32sa.imp"
# The descriptor-call / setjmp probes pin the 32-bit startup contracts the
# M5 task-6 fix round established: k32stk proves the __mod_init descriptor
# call writes NOTHING above the caller's stack pointer (the wrapper's LR
# save lives in its frame -- a 32-byte frame with a 40(1) LR slot stored
# into the caller's stack), k32mipres the r3-r5 argument preservation, and
# k32sj/k32sjrt the AIX __setjmp stub path (operations 0/2 + longjmp
# round-trips). k32px/k32regs/k32addr stay VM-only (they need IBM's crt0,
# so the argc gap they measure cannot arise under this suite's own crt0).
build k32stk    "$progs/k32stk.c"
build k32mipres "$progs/k32mipres.c"
build k32sj     "$progs/k32sj.c"
build k32sjrt   "$progs/k32sjrt.c"
# k32priv imports the __aixlibc_* private symbols that ONLY the open shr.o
# exports: under the kit sysroot (and under the VM-native LIBPATH run -- the
# M5 task-6 discriminator) a successful load proves the open libc resolved.
build k32priv "$progs/k32priv.c"
# k32str exercises the FULL plain string-name set the 64-bit side provides
# (piece 3: strcmp/strcpy/memcpy/strcat; piece 4: memmove/strncpy/strncat/
# bcopy) that the 32-bit shr.o did not export until M5 task 5 pieces 3+4.
# -fno-builtin forces a real external .X reference for each (default codegen
# inlines strcpy/strcat and lowers memcpy/memmove/bcopy to the ___memmove
# millicode, which would not test them). k32strdf builds the same source at
# DEFAULT flags: .strcmp/.strncat stay external references there (measured),
# so it proves the plain exports also resolve for a default-codegen guest --
# the path real guests use.
build k32str    "$progs/k32str.c"  -fno-builtin
build k32strdf  "$progs/k32str.c"
build t32echo "$progs/tools32_echo.c"
build t32head "$progs/tools32_head.c"
build t32cat  "$progs/tools32_cat.c"

run hello    "hello from a Linux-linked AIX binary" 0
run k32sys   "k32sys: done"  0
run k32cfg   "k32cfg: done"  0
run k32kcall "k32kcall: done" 0
run k32kload "k32kload: done" 0
run k32sig   "k32sig: done"  0
run k32sa    "k32sa: done"   0
run k32stk    "k32stk: done"    0
run k32mipres "k32mipres: done" 0
run k32sj     "k32sj: done"     0
run k32sjrt   "k32sjrt: done"   0
run k32priv  "k32priv: done" 0
run k32str    "k32str: done"  0
run k32strdf  "k32str: done"  0

# k32fs needs real files: a file of a known size and a directory holding it.
mkdir "$work/d"
printf '0123456789abcdef' > "$work/d/f"
fsz=$(wc -c < "$work/d/f")
got=$(AIXEMU_LIB="$lib32" timeout 60 "$root/aixemu/aixemu32" "$work/k32fs" \
      "$work/d/f" "$fsz" "$work/d" f 2>&1); rc=$?
if [[ $rc == 0 && $(printf '%s' "$got" | tail -1) == "k32fs: done" ]]; then
  echo "PASS k32fs (exit $rc)"
else
  echo "FAIL k32fs (exit $rc)"; printf '%s\n' "$got"; fail=1
fi

# newfstatat (291) at 32-bit also drives the AIX root overlay (aixemu's xpath):
# an absolute path is probed under AIXEMU_ROOT first and the overlay wins.
# Shadow the file with a DIFFERENT size; a broken newfstatat would silently fall
# back to the host's file and the size check would fail.
ov="$work/ov"
mkdir -p "$ov$work/d"
printf '0123456789ABCDEFGHIJ' > "$ov$work/d/f"
got=$(AIXEMU_ROOT="$ov" AIXEMU_LIB="$lib32" timeout 60 "$root/aixemu/aixemu32" \
      "$work/k32fs" "$work/d/f" 20 "$work/d" f 2>&1); rc=$?
if [[ $rc == 0 && $(printf '%s' "$got" | tail -1) == "k32fs: done" ]]; then
  echo "PASS k32fs-root-overlay (exit $rc)"
else
  echo "FAIL k32fs-root-overlay (exit $rc)"; printf '%s\n' "$got" | tail -6; fail=1
fi

# --- the 32-bit tool gate: echo/head/cat equivalents under aixemu32 ---
# READ-ONLY invocations. IBM's own /usr/bin/echo,head,cat ARE 32-bit XCOFF
# (0x01DF) but do not run under aixemu32 (SIGSEGV, not SIGILL -- see the
# task-5 report), so these kit-built equivalents stand in for them: the same
# open/fstat/read/write/close kernel-call path through OUR 32-bit stack.
printf 'line1\nline2\nline3\n' > "$work/h"
printf 'hello tools\n' > "$work/c"

tools() { # name want args...
  local name=$1 want=$2; shift 2
  local got rc
  got=$(AIXEMU_LIB="$lib32" timeout 60 "$root/aixemu/aixemu32" "$work/$name" "$@" 2>&1); rc=$?
  if [[ $rc == 0 && "$got" == "$want" ]]; then
    echo "PASS $name (exit $rc)"
  else
    echo "FAIL $name (exit $rc, want [$want])"; echo "  got: [$got]"; fail=1
  fi
}
tools t32echo "hello 32-bit tools" hello 32-bit tools
tools t32cat  "hello tools" "$work/c"
tools t32head "line1
line2" -n 2 "$work/h"

exit $fail
