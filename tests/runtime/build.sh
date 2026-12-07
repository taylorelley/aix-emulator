#!/usr/bin/env bash
# Build runtime tests with the aixkit toolchain into build/runtime.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd); here=$root/tests/runtime; out=$root/build/runtime
export PATH="$root/build/aixkit/bin:$PATH"; mkdir -p "$out"
aix-cc  -O1 "$here/args.c"    -o "$out/args"
aix-cc  -O1 "$here/libc.c"    -o "$out/libc"
aix-c++ -O1 -fno-exceptions -nostdlib++ "$here/ctors.cc" -o "$out/ctors"
aix-cc  -O1 "$here/threads.c" -o "$out/threads" -lpthreads
aix-cc  -O2 -Wall "$here/jmp.c" -o "$out/jmp"
aix-cc  -O2 -Wall "$here/math.c" -o "$out/math" -lm
aix-cc  -O2 -Wall "$here/int128.c" -o "$out/int128"
aix-c++ -O2 -std=c++17 "$here/cxx.cc" -o "$out/cxx" -lpthreads
aix-cc  -O2 -Wall "$here/headers.c" -o "$out/headers" -lpthreads   # real <stdio.h> etc.
cp "$here/run-on-aix.sh" "$out/"
ls "$out"
