#!/usr/bin/env bash
# Build LLVM libc++ / libc++abi / libunwind 18.1.8 (Apache-2.0 WITH
# LLVM-exception) for 64-bit AIX with the aixkit toolchain, as static
# libraries, and install them into the open sysroot:
#   headers -> sysroot/opt/IBM/openxlCSDK/include/c++/v1   (clang's AIX path)
#   libs    -> sysroot/usr/lib/libc++.a, libc++abi.a (with libunwind merged:
#              clang's AIX driver links -lc++ -lc++abi only)
# Run after tools/mksysroot.sh + tools/mkkit.sh; re-runs mkkit at the end.
#   tools/build-libcxx.sh
set -euo pipefail

v=18.1.8
root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/build/src/llvm-rt"
bld="$src/build-aix"
sysroot="$root/build/sysroot"
export PATH="$root/build/aixkit/bin:$root/build/pyenv/bin:$PATH"
mkdir -p "$src"

declare -A sha=(
  [runtimes]=9997c2e91e5438e2963306ba5019d85b5384b467535632738d8670ced8f07cb3
  [libcxx]=bdecf90be0072bc720fd5c9c8ab061cdb197edd0c8ad3e170dc3e6bfaa49f388
  [libcxxabi]=256c30d724eeb72713bc08ae1692f53aaf4ebe8a1d662c92bf59e69d6c53dce9
  [libunwind]=c31577d16978b0da0e472ef751f74893a5b459a7ea4a383b75f7ab93cf1e6877
  [cmake]=59badef592dd34893cd319d42b323aaa990b452d05c7180ff20f23ab1b41e837
  [llvm]=f68cf90f369bc7d0158ba70d860b0cb34dbc163d6ff0ebc6cfa5e515b9b2e28d
)
for c in "${!sha[@]}"; do
  t="$src/$c-$v.src.tar.xz"
  [[ -s "$t" ]] || curl -sSfL -o "$t" "https://github.com/llvm/llvm-project/releases/download/llvmorg-$v/$c-$v.src.tar.xz"
  echo "${sha[$c]}  $t" | sha256sum -c --quiet
  if [[ ! -d "$src/$c" ]]; then
    if [[ $c == llvm ]]; then   # only the CMake modules are needed from llvm/
      tar xf "$t" -C "$src" --wildcards "llvm-$v.src/cmake/*" "llvm-$v.src/utils/llvm-lit/*" "llvm-$v.src/utils/lit/*"
    else
      tar xf "$t" -C "$src"
    fi
    mv "$src/$c-$v.src" "$src/$c"
  fi
done

# Upstream writes `if(${CMAKE_SYSTEM_NAME} MATCHES "AIX")`, which expands to
# `if(AIX MATCHES "AIX")`; CMake defines the variable AIX=1 when targeting
# AIX, so the test compares "1" and silently skips the AIX-only settings
# (Unwind_AIXExtras.cpp, excluding cxa_thread_atexit.cpp, ...). Use the
# variable form instead.
grep -rl --include=CMakeLists.txt '${CMAKE_SYSTEM_NAME} MATCHES "AIX"' "$src/libunwind" "$src/libcxxabi" "$src/libcxx" \
  | xargs -r sed -i 's/\${CMAKE_SYSTEM_NAME} MATCHES "AIX"/CMAKE_SYSTEM_NAME MATCHES "AIX"/g' \
  || true   # grep finds nothing once patched (re-runs)

command -v cmake >/dev/null || { echo "cmake required (e.g. pip install cmake)" >&2; exit 1; }
[[ -x "$root/build/pyenv/bin/ninja" ]] || { python3 -m venv "$root/build/pyenv"; "$root/build/pyenv/bin/pip" install -q ninja; }

rm -rf "$bld"   # static-library try-compiles cache false positives; start clean
cmake -G Ninja -S "$src/runtimes" -B "$bld" \
  -DCMAKE_SYSTEM_NAME=AIX -DCMAKE_SYSTEM_PROCESSOR=powerpc64 \
  -DCMAKE_C_COMPILER=aix-cc -DCMAKE_CXX_COMPILER=aix-c++ -DCMAKE_ASM_COMPILER=aix-cc \
  -DCMAKE_AR="$(command -v aix-ar)" -DCMAKE_RANLIB="$(command -v aix-ranlib)" -DCMAKE_NM="$(command -v aix-nm)" \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_ENABLE_RUNTIMES="libunwind;libcxxabi;libcxx" -DLLVM_INCLUDE_TESTS=OFF \
  -DLIBCXX_ENABLE_SHARED=OFF -DLIBCXX_ENABLE_STATIC=ON \
  -DLIBCXXABI_ENABLE_SHARED=OFF -DLIBCXXABI_ENABLE_STATIC=ON \
  -DLIBUNWIND_ENABLE_SHARED=OFF -DLIBUNWIND_ENABLE_STATIC=ON \
  -DLIBCXX_CXX_ABI=libcxxabi -DLIBCXXABI_USE_LLVM_UNWINDER=ON -DLIBCXX_ABI_VERSION=1 \
  -DLIBCXX_ENABLE_ABI_LINKER_SCRIPT=OFF -DLIBCXXABI_HAS_CXA_THREAD_ATEXIT_IMPL=OFF \
  -DLIBCXX_USE_COMPILER_RT=OFF -DLIBCXXABI_USE_COMPILER_RT=OFF -DLIBUNWIND_USE_COMPILER_RT=OFF \
  -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXXABI_INCLUDE_TESTS=OFF -DLIBUNWIND_INCLUDE_TESTS=OFF \
  -DLIBCXX_INCLUDE_BENCHMARKS=OFF > "$src/cmake.log"
ninja -C "$bld" > "$src/build.log" || { grep -m20 'error' "$src/build.log"; exit 1; }

inc="$sysroot/opt/IBM/openxlCSDK/include/c++"
rm -rf "$inc"; mkdir -p "$inc"
cp -a "$bld/include/c++/v1" "$inc/"
cp "$bld/lib/libc++.a" "$bld/lib/libc++experimental.a" "$sysroot/usr/lib/"
# libc++abi.a + libunwind members (distinct object names).
work=$(mktemp -d)
( cd "$work" && aix-ar x "$bld/lib/libunwind.a" )
cp "$bld/lib/libc++abi.a" "$sysroot/usr/lib/libc++abi.a"
aix-ar rcs "$sysroot/usr/lib/libc++abi.a" "$work"/*.o
rm -rf "$work"

"$root/tools/mkkit.sh" > /dev/null
echo "libc++ $v installed: $(aix-ar t "$sysroot/usr/lib/libc++.a" | wc -l) + $(aix-ar t "$sysroot/usr/lib/libc++abi.a" | wc -l) objects"
