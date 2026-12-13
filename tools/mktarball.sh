#!/usr/bin/env bash
# Assemble a release tarball of the aixkit toolchain (build/aixkit).
# Bundles the relocatable kit with the project LICENCE (MIT), the
# third-party licence texts (third_party/licenses/), the GPL
# source-availability / attribution notice (NOTICE), the binutils build
# script and patches (source/tools/), plus a short README.
#
#   tools/mktarball.sh [OUTPUT.tar.gz]
#
# Requires: build/aixkit (tools/mkkit.sh, then tools/build-libcxx.sh) and a
# clean git checkout: the shipped NOTICE and README name the commit the kit
# was built from, so the GPL source offer points at an exact tree.
# Limitation: the stamp binds HEAD at pack time, not the commit the kit
# binaries were built at — nothing here proves build/aixkit was built from
# the stamped tree (the dirty-tree refusal below only checks the working
# tree at pack time). The kit binaries must have been built from that tree
# for the stamp to be an exact source offer.
# AIXKIT_ALLOW_DIRTY=1 packs a dirty tree anyway (for local testing only;
# the stamp then says the tree had uncommitted changes).
# AIXKIT_VERSION overrides the version stamped into the archive
# (default: git describe).
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
kit="$root/build/aixkit"
die() { echo "mktarball: $*" >&2; exit 1; }
[[ -d "$kit" ]] || die "build/aixkit not found; run tools/mkkit.sh first"
[[ -f "$root/LICENCE" ]] || die "LICENCE missing"
[[ -f "$root/NOTICE" ]]  || die "NOTICE missing"

# Everything NOTICE and the README below say the kit contains.
for f in bin/aix-cc bin/aix-ld libexec/aixkit/binutils/bin share/aixkit/powerpc64-ibm-aix.cfg \
         sysroot/usr/lib/libc.a sysroot/usr/lib/libm.a \
         sysroot/usr/lib/libgcc.a sysroot/usr/lib/libgcc_s.a \
         sysroot/usr/lib/libc++.a sysroot/usr/lib/libc++abi.a sysroot/usr/lib/libc++experimental.a \
         sysroot/opt/IBM/openxlCSDK/include/c++/v1; do
  [[ -e "$kit/$f" ]] || die "build/aixkit/$f missing; run tools/mkkit.sh and tools/build-libcxx.sh"
done

# The source offer names the exact commit, so pack only a committed tree.
commit=$(git -C "$root" rev-parse HEAD 2>/dev/null) || die "not a git checkout; cannot stamp the commit"
if [[ -n $(git -C "$root" status --porcelain) ]]; then
  [[ ${AIXKIT_ALLOW_DIRTY:-} == 1 ]] || die "working tree has uncommitted changes; commit them, or set AIXKIT_ALLOW_DIRTY=1 for a local test build"
  commit_note="$commit plus uncommitted changes (local test build, not a release)"
else
  commit_note=$commit
fi

# NOTICE lists the patches the build applies; refuse to ship a stale list.
patches=$(cd "$root/tools/patches" && ls binutils-*.patch | LC_ALL=C sort)
listed=$(sed -n 's/^ *- \(binutils-.*\.patch\)$/\1/p' "$root/NOTICE" | LC_ALL=C sort)
[[ $patches == "$listed" ]] || die "NOTICE patch list does not match tools/patches/binutils-*.patch"

VERSION=${AIXKIT_VERSION:-$(git -C "$root" describe --tags --always --dirty)}
out=${1:-$root/build/aixkit-$VERSION.tar.gz}
mtime=$(git -C "$root" log -1 --format=%ct HEAD)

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

# The binutils build script and patches, in their repository layout so
# source/tools/build-binutils.sh runs as is (it builds under source/build).
mkdir -p "$top/source/tools/patches"
install -m 755 "$root/tools/build-binutils.sh" "$top/source/tools/"
for p in $patches; do install -m 644 "$root/tools/patches/$p" "$top/source/tools/patches/"; done

# GPL source-availability / attribution notice, stamped with this build.
{
  cat "$root/NOTICE"
  printf '\n\nThis build\n----------\n\n'
  printf '  aixkit version: %s\n' "$VERSION"
  printf '  built from commit: %s\n' "$commit_note"
  printf '  of https://github.com/taylorelley/aix-emulator\n\n'
  printf '  Bundled in source/tools/ (sha256):\n'
  (cd "$top/source/tools" && sha256sum build-binutils.sh patches/*.patch | sed 's/^/    /')
} > "$top/NOTICE"
chmod 644 "$top/NOTICE"

# A short tarball README: what this is, the licence summary, how to use it.
cat >"$top/README.md" <<EOF
aixkit $VERSION release tarball
=================================

aixkit is an open-source toolset for building and running 64-bit AIX
(powerpc64-ibm-aix) software on Linux. This archive is the relocatable
toolchain kit: unpack it and put \`bin/\` on your PATH.

Built from commit $commit_note
of https://github.com/taylorelley/aix-emulator.

Contents
--------

  bin/                      aix-cc, aix-c++, aix-ld and the binutils suite
  libexec/aixkit/binutils/  GNU binutils 2.47 built for the AIX target
  share/aixkit/             the clang target config
  sysroot/                  open AIX headers + libc.a, libm.a, libgcc*.a,
                            libc++*.a, the libc++ headers and the
                            program-entry objects
  source/tools/             the binutils build script and its patches
  LICENCE                   the aixkit project licence (MIT)
  NOTICE                    third-party notices + the binutils GPL source offer
  third-party-licenses/     the verbatim third-party licence texts
  README.md                 this file

Licences
--------

The aixkit project code is MIT (see LICENCE). The archive redistributes
third-party components under their own licences: GNU binutils 2.47
(GPL-3.0-or-later, with libiberty GPL-/LGPL-2.0-or-later and the bundled
zlib under the zlib licence), musl 1.2.6 (MIT) and the LLVM runtime
(Apache-2.0 WITH LLVM-exception). The full texts are in
third-party-licenses/; NOTICE explains where to obtain the complete
corresponding source for the GPL binutils binaries.

Usage
-----

  export PATH=\$PWD/aixkit-$VERSION/bin:\$PATH
  aix-cc hello.c -o hello                       # 64-bit AIX executable
  aix-c++ -std=c++17 app.cc -o app -lpthreads   # C++

The kit does not bundle clang; aix-cc / aix-c++ drive the host clang
(18 or later), overridable with AIXKIT_CLANG.

Further reading
---------------

Full documentation (the user guide, the clean-room provenance rules and
the recorded ABI facts) is in the source repository:

  https://github.com/taylorelley/aix-emulator   (docs/USER-GUIDE.md)
EOF

# Reproducible archive: fixed owner, order and timestamps (the commit date).
mkdir -p "$(dirname "$out")"
tar --owner=0 --group=0 --numeric-owner --sort=name --mtime="@$mtime" \
    -C "$stage" -cf - "aixkit-$VERSION" | gzip -n > "$out"
echo "aixkit $VERSION tarball -> $out ($(du -h "$out" | cut -f1))"
