#!/usr/bin/env bash
# Assemble a release tarball of the aixkit toolchain (build/aixkit).
# Bundles the relocatable kit with the project LICENCE (MIT), the
# third-party licence texts (third_party/licenses/) and the GPL
# source-availability / attribution notice (NOTICE), plus a short README.
#
#   tools/mktarball.sh [OUTPUT.tar.gz]
#
# Requires: build/aixkit (tools/mkkit.sh, then tools/build-libcxx.sh).
# The final release is built from the merged tree and published by the
# owner; this script assembles the archive. AIXKIT_VERSION overrides the
# version stamped into the archive (default: git describe, else "dev").
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
kit="$root/build/aixkit"
[[ -d "$kit" ]] || { echo "build/aixkit not found; run tools/mkkit.sh first" >&2; exit 1; }
[[ -f "$root/LICENCE" ]] || { echo "LICENCE missing" >&2; exit 1; }
[[ -f "$root/NOTICE" ]]  || { echo "NOTICE missing" >&2; exit 1; }

VERSION=${AIXKIT_VERSION:-$(git -C "$root" describe --tags --always --dirty 2>/dev/null || echo dev)}
out=${1:-$root/build/aixkit-$VERSION.tar.gz}

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
top="$stage/aixkit-$VERSION"
mkdir -p "$top"

# The relocatable kit: bin/, libexec/ (GNU binutils + aix-ld), share/, sysroot/.
# cp -a preserves the kit's relative symlinks (aix-c++ -> aix-cc, etc.).
cp -a "$kit"/. "$top"/

# Project licence (MIT) + the third-party licence texts.
install -m 644 "$root/LICENCE" "$top/LICENCE"
mkdir -p "$top/third-party-licenses"
cp -a "$root"/third_party/licenses/. "$top/third-party-licenses/"

# GPL source-availability / attribution notice (ships the binutils source offer).
install -m 644 "$root/NOTICE" "$top/NOTICE"

# A short tarball README: what this is, the licence summary, how to use it.
cat >"$top/README.md" <<EOF
aixkit $VERSION — release tarball
=================================

aixkit is an open-source toolset for building and running 64-bit AIX
(powerpc64-ibm-aix) software on Linux. This archive is the relocatable
toolchain kit: unpack it and put \`bin/\` on your PATH.

Contents
--------

  bin/                      aix-cc, aix-c++, aix-ld and the binutils suite
  libexec/aixkit/binutils/  GNU binutils 2.47 built for the AIX target
  share/aixkit/             the clang target config
  sysroot/                  open AIX headers + libc.a, libm.a, libgcc*.a,
                            libc++*.a and the program-entry objects
  LICENCE                   the aixkit project licence (MIT)
  NOTICE                    third-party notices + the binutils GPL source offer
  third-party-licenses/     the verbatim third-party licence texts
  README.md                 this file

Licences
--------

The aixkit project code is MIT (see LICENCE). The archive redistributes
third-party components under their own licences — GNU binutils 2.47
(GPL-3.0-or-later, with libiberty GPL-/LGPL-2.0-or-later), musl 1.2.6
(MIT) and the LLVM runtime (Apache-2.0 WITH LLVM-exception). The full
texts are in third-party-licenses/; NOTICE explains where to obtain the
complete corresponding source for the GPL binutils binaries.

Usage
-----

  export PATH=\$PWD/aixkit-$VERSION/bin:\$PATH
  aix-cc hello.c -o hello                       # 64-bit AIX executable
  aix-c++ -std=c++17 app.cc -o app -lpthreads   # C++

The kit does not bundle clang; aix-cc / aix-c++ drive the host clang
(18 or later), overridable with AIXKIT_CLANG.

Further reading
---------------

Full documentation — the user guide, the clean-room provenance rules and
the recorded ABI facts — is in the source repository:

  https://github.com/taylorelley/aix-emulator   (docs/USER-GUIDE.md)
EOF

mkdir -p "$(dirname "$out")"
tar -czf "$out" -C "$stage" "aixkit-$VERSION"
echo "aixkit $VERSION tarball -> $out ($(du -h "$out" | cut -f1))"