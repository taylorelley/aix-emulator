#!/usr/bin/env bash
# aixemu checks: run IBM's 64-bit AIX programs (from the user's own AIX
# system, in private/; see vm/fetch-ref.sh) and an aixkit-built program on
# Linux. Skips when the private files are absent.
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
  if [[ "$got" == "$want" ]]; then echo "PASS $name"; else echo "FAIL $name (rc=$rc)"; echo "  want: $want"; echo "  got:  $got"; fail=1; fi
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

# M5 32-bit execution gate (hello + k32 probes + the 32-bit tool equivalents
# under qemu-ppc via the width-dispatched aixemu32). Self-skipping when the
# 32-bit stack (qemu-ppc, aixemu32, the kit, build/libc32) is not built, so
# it is safe to wire unconditionally; not part of the CI build matrix (CI
# builds no emulator) -- run it locally after vm/build-qemu.sh +
# aixemu/build.sh + libc/build.sh --target=powerpc-ibm-aix + tools/mkkit.sh.
if "$root/tests/aixemu/progs/exec32.sh"; then :; else fail=1; fi
exit $fail
