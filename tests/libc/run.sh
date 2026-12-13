#!/usr/bin/env bash
# aixlibc checks: build the open-source libc and run AIX programs on Linux
# (aixemu) with it instead of IBM's libraries -- aixkit-built programs always,
# IBM's own programs when the user's private copies are present.
set -uo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
"$root/libc/build.sh" | tail -1 || exit 1
lib="$root/build/libc"
E="$root/aixemu/aixemu"
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
fail=0
check() { # name expected command...
  local name=$1 want=$2; shift 2
  local got; got=$("$@" 2>&1); local rc=$?
  if [[ "$got" == "$want" ]]; then echo "PASS $name"; else echo "FAIL $name (rc=$rc)"; echo "  want: $want"; echo "  got:  $got"; fail=1; fi
}
cc="$root/build/aixkit/bin/aix-cc"
"$cc" -O1 "$root/tests/linktest/progs/hello.c" -o "$work/hello"
check "hello + exit status" $'hello from a Linux-linked AIX binary\n2' bash -c "AIXEMU_LIB='$lib' '$E' '$work/hello' x y; echo \$?"

# a failed build would leave stale binaries that can still PASS: stop
"$root/tests/runtime/build.sh" >/dev/null || { echo "FAIL runtime build"; exit 1; }
rt="$root/build/runtime"
# shlib hardcodes /tmp/aixkit-runtime (the VM staging path) for its
# dlopen'd libplug.a and its load-time libgreet.a import; stage the
# archives there so the suite is self-contained (tests/runtime/shlib
# is a read-only gate).
mkdir -p /tmp/aixkit-runtime &&
  cp -f "$rt/libgreet.a" "$rt/libplug.a" /tmp/aixkit-runtime/ ||
  { echo "FAIL runtime staging"; exit 1; }
for t in libc jmp math int128 threads shlib; do
  got=$(cd "$rt" && AIXEMU_LIB="$lib:." "$E" "./$t" 2>&1 | tail -1)
  if [[ $got == OK* ]]; then echo "PASS runtime $t"; else echo "FAIL runtime $t: $got"; fail=1; fi
done
# ctors: static constructors run before main (__rtinit), and the destructor
# runs exactly once at exit, after main's OK line, with a clean exit status.
got=$(cd "$rt" && AIXEMU_LIB="$lib:." "$E" "./ctors" 2>&1); rc=$?
if [[ $rc -eq 0 && $(head -1 <<<"$got") == OK* && $(tail -1 <<<"$got") == "dtor ran" \
      && $(grep -c '^dtor ran$' <<<"$got") -eq 1 ]]; then
  echo "PASS runtime ctors"
else
  echo "FAIL runtime ctors (rc=$rc): $got"; fail=1
fi

# IBM's programs on the open libc (needs the user's private copies)
if [[ -x "$root/private/vm-ref/bin/ls" ]]; then
  AIXEMU_LIB="$lib" "$root/tests/aixemu/run.sh" || fail=1
fi

# M3 missing-exports suite (plan Task 7): the seven wave probes + the
# IBM-binary load tests. The probes need only build/libc (built above);
# the load tests skip without the private binaries.
"$root/tests/m3/run.sh" || fail=1
exit $fail
