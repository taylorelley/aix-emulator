#!/usr/bin/env bash
# Assemble a relocatable aixkit toolchain into build/aixkit (or $1).
#   tools/mkkit.sh [PREFIX]
# Requires: build/toolchain (tools/build-binutils.sh), build/sysroot (tools/mksysroot.sh).
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
kit=${1:-$root/build/aixkit}

[[ -x "$root/build/toolchain/bin/powerpc-ibm-aix7.2-ld" ]] || { echo "run tools/build-binutils.sh first" >&2; exit 1; }
[[ -d "$root/build/sysroot" ]] || { echo "run tools/mksysroot.sh first" >&2; exit 1; }

rm -rf "$kit"
mkdir -p "$kit/bin" "$kit/libexec/aixkit" "$kit/share/aixkit"

install -m 755 "$root/kit/bin/aix-cc" "$root/kit/bin/aix-binutil" "$kit/bin/"
ln -s aix-cc "$kit/bin/aix-c++"
for t in ar as nm objdump objcopy ranlib size strip strings addr2line c++filt; do
  ln -s aix-binutil "$kit/bin/aix-$t"
done
install -m 755 "$root/kit/libexec/aix-ld" "$kit/libexec/aixkit/aix-ld"
ln -s ../libexec/aixkit/aix-ld "$kit/bin/aix-ld"
cp -a "$root/build/toolchain" "$kit/libexec/aixkit/binutils"
install -m 644 "$root/kit/share/powerpc64-ibm-aix.cfg" "$kit/share/aixkit/"
cp -a "$root/build/sysroot" "$kit/sysroot"

echo "aixkit: $kit  (add $kit/bin to PATH)"
