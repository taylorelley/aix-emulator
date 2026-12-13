#!/usr/bin/env bash
# M3 missing-exports suite (missing-exports plan, Task 7): the seven
# wave probes plus the IBM-binary load tests.
#
#   tests/m3/run.sh
#
# Probes: build each wave probe (m3wave1 .. m3wave6) with aixkit against
# build/libc/libc.a and run it under aixemu; expect "OK <name>" and rc 0
# (the build/run commands per the probes' headers).
#
# Load tests: run the previously-unloadable IBM binaries under aixemu
# with our libc, with the import-side stub fixtures (tests/m3/stubs/)
# for the IBM archives absent from the open sysroot. READ-ONLY
# invocations only. PASS = the binary got past import resolution: no
# "not exported" / "cannot find" message, no fault at pc 0 (the
# unresolved-call signature), and the binary's own diagnostic present —
# its own failure or usage is a PASS (the plan's load-gate convention;
# it proves the imports resolved). csum's post-failure get_meta trap is
# a documented fixture artifact (Task 4 report) and is tolerated.
#
# Bounded (timeouts), no VM. build/libc must exist — it is built when
# missing; tests/libc/run.sh builds it before calling this suite.
set -uo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
E="$root/aixemu/aixemu"
lib="$root/build/libc"
cc="$root/build/aixkit/bin/aix-cc"
fail=0

[[ -f "$lib/libc.a" ]] ||
  "$root/libc/build.sh" >/dev/null 2>&1 ||
  { echo "FAIL m3 (libc build)"; exit 1; }

work=$(mktemp -d); trap 'rm -rf "$work"' EXIT

# ---- the seven wave probes ----
for p in m3wave1 m3ctors m3localex m3af m3wave3 m3wave4 m3wave6; do
  src="$root/tests/aixemu/progs/$p.c"
  if ! "$cc" -O1 "$src" -o "$work/$p" "$lib/libc.a" >"$work/$p.build" 2>&1; then
    echo "FAIL $p probe (build)"; tail -2 "$work/$p.build"; fail=1; continue
  fi
  out=$(AIXEMU_LIB="$lib" timeout 30 "$E" "$work/$p" 2>&1)
  rc=$?
  if [[ $rc == 0 && "$out" == *"OK $p"* ]]; then
    echo "PASS $p probe"
  else
    echo "FAIL $p probe (rc=$rc)"; echo "$out" | tail -3; fail=1
  fi
done

# ---- IBM-binary load tests (need the private copies; aixemu loads the
# XCOFF by reading it — the sysroot copies carry no host +x bit) ----
bin="$root/private/sysroot/usr/bin"
if [[ -r "$bin/ps" && -r "$bin/at" && -r "$bin/csum" && -r "$bin/crontab" ]]; then
  # The import-side stub fixtures for the absent IBM archives (the
  # provenance note is in each tests/m3/stubs/*.exports header); built
  # fresh per run with the mkstub pattern, never committed.
  stubs="$work/stubs"; mkdir -p "$stubs"
  for a in "$root"/tests/m3/stubs/*.exports; do
    archive=$(basename "${a%.exports}")
    mdir="$work/m-$archive"; mkdir -p "$mdir"
    if ! python3 -I "$root/tools/mkstub.py" "$a" "$mdir/shr_64.o" \
           --ld "$root/build/aixkit/bin/aix-ld" >/dev/null 2>&1 \
       || ! (cd "$mdir" && "$root/build/aixkit/bin/aix-ar" -X64 rc \
              "$stubs/$archive.a" shr_64.o >/dev/null 2>&1); then
      echo "FAIL $archive stub build"; fail=1
    fi
  done
  load() { # binary [args...] — PASS = got past import resolution
    local name=$1; shift
    local out bad=""
    out=$(AIXEMU_LIB="$lib:$stubs" timeout 60 "$E" "$bin/$name" "$@" 2>&1)
    [[ "$out" == *"not exported"* ]] && bad="$bad not-exported"
    [[ "$out" == *"cannot find"* ]] && bad="$bad cannot-find"
    [[ "$out" == *"at pc 0"* ]] && bad="$bad fault-at-0"
    [[ "$out" == *"$name:"* ]] || bad="$bad no-own-diagnostic"
    if [[ -n "$bad" ]]; then
      echo "FAIL $name load ($bad)"; echo "$out" | head -5; fail=1
    else
      echo "PASS $name load"
    fi
  }
  load ps
  load at
  load csum # the post-failure get_meta trap: documented fixture artifact
  load crontab -l
else
  echo "SKIP m3 load tests (no private/sysroot/usr/bin binaries)"
fi

exit $fail
