#!/usr/bin/env bash
# Build LLVM compiler-rt builtins (Apache-2.0 WITH LLVM-exception) for 64-bit AIX
# and install them as the sysroot's libgcc.a, the runtime library clang's AIX
# driver links (-lgcc -lgcc_s). Portable C builtins only; files that do not
# apply to AIX (other architectures, IBM 128-bit long double) are skipped.
#   tools/build-compiler-rt.sh [SYSROOT]
set -euo pipefail

ver=18.1.8
sha=e054e99a9c9240720616e927cb52363abbc8b4f1ef0286bad3df79ec8fdf892f
root=$(cd "$(dirname "$0")/.." && pwd)
sysroot=${1:-$root/build/sysroot}
src="$root/build/src"
work="$root/build/compiler-rt"
ar="$root/build/toolchain/bin/powerpc-ibm-aix7.2-ar"
mkdir -p "$src"; rm -rf "$work"; mkdir -p "$work"

tarball="$src/compiler-rt-$ver.src.tar.xz"
[[ -s "$tarball" ]] || curl -sSfL -o "$tarball" \
  "https://github.com/llvm/llvm-project/releases/download/llvmorg-$ver/compiler-rt-$ver.src.tar.xz"
echo "$sha  $tarball" | sha256sum -c --quiet
[[ -d "$src/compiler-rt-$ver.src" ]] || tar xf "$tarball" -C "$src"
b="$src/compiler-rt-$ver.src/lib/builtins"

cflags=(--target=powerpc64-ibm-aix -O2 -fno-builtin -isysroot "$sysroot" -w
        -DCOMPILER_RT_HAS_FLOAT16=0)

ok=0; skipped=()
for f in "$b"/*.c; do
  n=$(basename "$f" .c)
  if clang "${cflags[@]}" -c "$f" -o "$work/$n.o" 2>"$work/$n.err"; then
    ok=$((ok + 1)); rm -f "$work/$n.err"
  else
    skipped+=("$n")
  fi
done

rm -f "$sysroot/usr/lib/libgcc.a" "$sysroot/usr/lib/libgcc_s.a"
"$ar" -X64 rcs "$sysroot/usr/lib/libgcc.a" "$work"/*.o
"$ar" -X64 rc "$sysroot/usr/lib/libgcc_s.a"     # clang also links -lgcc_s; all builtins are static
echo "compiler-rt: $ok builtins -> libgcc.a; skipped ${#skipped[@]}: ${skipped[*]}"
