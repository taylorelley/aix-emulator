#!/usr/bin/env bash
# aixemu checks: run IBM's 64-bit AIX programs (from the user's own AIX
# system, in private/; see vm/fetch-ref.sh) and an aixkit-built program on
# Linux, plus the M4 probes (tests/aixemu/progs/, assertion form: each
# asserts the AIX record and exits 0 when every check holds). Skips when
# the private files are absent.
set -uo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
E="$root/aixemu/aixemu"
bin="$root/private/vm-ref/bin"
[[ -f "$root/private/vm-ref/libc.a" && -x "$bin/ls" ]] || { echo "SKIP aixemu (no private AIX libraries/programs)"; exit 0; }
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
fail=0
check() { # name expected command...
  local name=$1 want=$2; shift 2
  local got; got=$("$@" 2>&1); local rc=$?
  if [[ "$got" == "$want" ]]; then echo "PASS $name"; else echo "FAIL $name (rc=$rc)"; echo "  want: $want"; echo "  got:  $got"; fail=1; return 1; fi
}
mkdir "$work/d" && touch "$work/d/b" "$work/d/a"
check "ls" $'a\nb' "$E" "$bin/ls" "$work/d"
check "ls -l" "-rw-rw-r--" bash -c "'$E' '$bin/ls' -l '$work/d/a' | cut -c1-10"
"$root/build/aixkit/bin/aix-cc" -O1 "$root/tests/linktest/progs/hello.c" -o "$work/hello"
check "aixkit program + exit status" $'hello from a Linux-linked AIX binary\n2' bash -c "'$E' '$work/hello' x y; echo \$?"
if [[ -x "$bin/ksh93" ]]; then
  check "ksh93 builtins" "42 sub" "$E" "$bin/ksh93" -c 'x=$(echo sub); echo $((6*7)) $x'
  check "ksh93 fork/exec AIX+Linux, pipes" $'2\nAB' "$E" "$bin/ksh93" -c "'$bin/ls' '$work/d' | wc -l; echo ab | tr a-z A-Z"
  check "ksh93 exit status" "3" "$E" "$bin/ksh93" -c '(exit 3); echo $?'
fi
if [[ -x "$bin/make" && -f "$root/private/aixroot/usr/ccs/lib/aix.mk" ]]; then
  printf 'out: in\n\ttr a-z A-Z < in > out\n' > "$work/Makefile"; echo hi > "$work/in"
  check "make" "HI" bash -c "cd '$work' && '$E' '$bin/make' -s >/dev/null && cat out"
fi

# M4 probes, wired in assertion form (M4 task 7). Each probe asserts the
# AIX record (docs/abi/aixemu.md, docs/abi/aixlibc.md) and its exit code
# reflects pass/fail; the checks below compare the probe's final line with
# the exit status. The probe's stdout stays in $work/<probe>.log for the
# failure diff; a failing probe's stdout and stderr are printed. The four
# open-libc probes need build/libc (built by libc/build.sh /
# tests/libc/run.sh); klbc is the IBM-libc-guest loader-block probe: it
# loads the runtime test's plugin archive straight from build/runtime.
progs="$root/tests/aixemu/progs"
cc="$root/build/aixkit/bin/aix-cc"
"$cc" -O1 "$progs/ksigctx.c" -Wl,-bI:"$progs/ksigctx.imp" -o "$work/ksigctx"
"$cc" -O1 -Wall "$progs/ksigpub.c" -o "$work/ksigpub"
"$cc" -O1 "$progs/ksysinfo.c" -Wl,-bI:"$progs/ksysinfo.imp" -o "$work/ksysinfo"
"$cc" -O1 -Wall "$progs/kusers.c" -o "$work/kusers"
"$cc" -O1 -Wall "$progs/klbc.c" -o "$work/klbc"
runprobe() { # name expected-last-line AIXEMU_LIB timeout [args...] -- name's first word is the binary
  local name=$1 last=$2 libs=$3 t=$4 prog=${1%% *}; shift 4
  local args=""; (( $# )) && args=$(printf " '%s'" "$@")
  check "$name" "$last"$'\n'"rc=0" bash -c \
    "AIXEMU_LIB='$libs' timeout '$t' '$E' '$work/$prog'$args >'$work/$prog.log' 2>'$work/$prog.err'; rc=\$?; tail -1 '$work/$prog.log' 2>/dev/null; echo rc=\$rc" \
    || { echo "  --- $prog stdout"; sed 's/^/  | /' "$work/$prog.log"; echo "  --- $prog stderr"; sed 's/^/  | /' "$work/$prog.err"; }
}
if [[ -d "$root/build/libc" ]]; then
  runprobe "ksigctx (M4 signal delivery)" "ksigctx: done" "$root/build/libc" 120
  runprobe "ksigpub (M4 public sigaction)" "ksigpub: done (0 phase failures)" "$root/build/libc" 60
  runprobe "ksysinfo (M4 sysconfig/uname)" "ksysinfo: PASS" "$root/build/libc" 60
  runprobe "kusers (M4 users/groups)" "kusers: PASS" "$root/build/libc" 60
else
  echo "SKIP M4 open-libc probes (no build/libc; run libc/build.sh or tests/libc/run.sh first)"
fi
if "$root/tests/runtime/build.sh" >"$work/runtime-build.log" 2>&1 && [[ -f "$root/build/runtime/libplug.a" ]]; then
  runprobe "klbc (M4 loader-block load())" "klbc: done" "$root/private/vm-ref:$root/build/runtime" 120 \
    "$root/build/runtime/libplug.a"
else
  echo "FAIL klbc fixture (tests/runtime/build.sh)"; sed 's/^/  | /' "$work/runtime-build.log"; fail=1
fi
# M5 32-bit execution gate (hello + k32 probes + the 32-bit tool equivalents
# under qemu-ppc via the width-dispatched aixemu32). Self-skipping when the
# 32-bit stack (qemu-ppc, aixemu32, the kit, build/libc32) is not built, so
# it is safe to wire unconditionally; not part of the CI build matrix (CI
# builds no emulator) -- run it locally after vm/build-qemu.sh +
# aixemu/build.sh + libc/build.sh --target=powerpc-ibm-aix + tools/mkkit.sh.
if "$root/tests/aixemu/progs/exec32.sh"; then :; else fail=1; fi
exit $fail
