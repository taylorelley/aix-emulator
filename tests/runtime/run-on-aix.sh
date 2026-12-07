#!/bin/sh
# Runs ON the AIX VM. Prints one OK/FAIL line per test; exit status = failures.
cd "$(dirname "$0")"; fail=0
AIXKIT_TEST=yes ./args alpha beta; rc=$?; [ $rc -eq 42 ] && echo "OK exit-status" || { echo "FAIL exit-status ($rc)"; fail=$((fail+1)); }
for t in libc ctors threads headers jmp math int128 cxx shlib net; do ./$t || fail=$((fail+1)); done
echo "runtime failures: $fail"; exit $fail
