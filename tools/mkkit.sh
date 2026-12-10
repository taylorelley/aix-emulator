#!/usr/bin/env bash
# Assemble a relocatable aixkit toolchain into build/aixkit (or $1).
#   tools/mkkit.sh [PREFIX]
# Requires: build/toolchain (tools/build-binutils.sh), build/sysroot
# (tools/mksysroot.sh). Optional: build/libc32 (libc/build.sh
# --target=powerpc-ibm-aix) -- when present, its shr.o joins the kit's
# libc.a so the kit resolves BOTH widths; without it the kit is 64-bit-only
# and mkkit says so loudly (see the 32-bit member section below).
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
install -m 644 "$root/kit/share/powerpc-ibm-aix.cfg" "$kit/share/aixkit/"
cp -a "$root/build/sysroot" "$kit/sysroot"

# 32-bit header tree. clang resolves <sysroot>/usr/include for BOTH widths --
# there is no per-width include convention -- while the open sysroot stages the
# two width-selected header trees side by side (usr/include 64-bit,
# usr/include32 32-bit; tools/mkheaders.sh). A -maix32 build pointed at the
# shared sysroot therefore compiles the GUEST against the 64-bit layouts
# (struct stat 136 bytes with st_size at +132, sigset_t 32) while linking the
# 32-bit libc, which libc/build.sh builds against include32 (struct stat 116
# with st_size at +28, sigset_t 8) -- an ABI mismatch that corrupts every
# layout-sensitive call. Give the 32-bit config its own sysroot view: its
# usr/include is the 32-bit tree and its usr/lib is the kit's (both widths of
# libc.a live there, as on AIX).
mkdir -p "$kit/sysroot32/usr"
cp -a "$root/build/sysroot/usr/include32" "$kit/sysroot32/usr/include"
ln -s ../../sysroot/usr/lib "$kit/sysroot32/usr/lib"
sed -i 's#^--sysroot=.*#--sysroot=<CFGDIR>/../../sysroot32#' "$kit/share/aixkit/powerpc-ibm-aix.cfg"

# 32-bit libc into the kit sysroot. AIX keeps BOTH widths in one
# /usr/lib/libc.a -- the VM's own archive carries shr.o (32-bit) and shr_64.o
# (64-bit) side by side. The open sysroot's libc.a is 64-bit-only
# (mksysroot.sh builds it from the 64-bit stub set), so a -maix32 guest build
# finds no libc.a(shr.o) to resolve against and fails with undefined
# references unless the caller adds an explicit -L to the 32-bit build
# directory. Install the 32-bit member here so a fresh kit resolves BOTH
# widths out of its own sysroot, as AIX does.
#
# The member is OPTIONAL, not a precondition: .github/workflows/ci.yml
# assembles the kit straight after mksysroot.sh without ever building a libc
# (CI is a 64-bit smoke test -- check.sh's ABI/decl checks plus one 64-bit
# link smoke; no emulator, no 32-bit guests), so requiring build/libc32 here
# turns a fresh checkout red. When the 32-bit libc IS built -- the order
# documented in docs/HANDOFF.md, which builds both libc widths before mkkit --
# the kit carries both widths as AIX does; when it is not, the kit is
# 64-bit-only and mkkit WARNES about it, because a 64-bit-only kit is a fact
# worth seeing rather than something to swallow silently.
ar32="$root/build/toolchain/bin/powerpc-ibm-aix7.2-ar"
if [[ -f "$root/build/libc32/libc.a" ]]; then
  work=$(mktemp -d)
  ( cd "$work" && "$ar32" x "$root/build/libc32/libc.a" shr.o )
  "$ar32" r "$kit/sysroot/usr/lib/libc.a" "$work/shr.o"
  rm -rf "$work"
else
  echo "mkkit: WARNING -- build/libc32/libc.a is missing; this kit's libc.a is 64-BIT ONLY" >&2
  echo "mkkit:       (a -maix32 guest build will not resolve its own libc; build it with" >&2
  echo "mkkit:        libc/build.sh --target=powerpc-ibm-aix, then re-run tools/mkkit.sh)" >&2
fi

# 32-bit crt: clang's 32-bit AIX driver asks for crt0.o/crti.o (the 64-bit
# driver asks for crt0_64.o/crti_64.o, which mksysroot.sh builds). The
# sysroot/crt/*_32.c sources are built here at 32-bit width and installed
# under the 32-bit names.
#
# The build MUST carry the kit's 32-bit codegen baseline, read from the very
# config file installed beside it (single source of truth -- the two cannot
# drift). clang's default powerpc-ibm-aix emits isel-family instructions
# (ISA 2.06+) for branchless selects, and crt0's post-main path carries one
# (iseleq): a guest linking this crt0 SIGILLs (rc 132) on a pre-isel Book-A
# CPU (qemu-ppc 604/740/750). Reading -mcpu from the config keeps a fresh
# kit's crt0 isel-free, exactly like every aix-cc -maix32 guest build.
mcpu32=$(sed -n 's/^-mcpu=\(.*\)$/-mcpu=\1/p' "$root/kit/share/powerpc-ibm-aix.cfg" | head -1)
[[ -n $mcpu32 ]] || { echo "mkkit: powerpc-ibm-aix.cfg carries no -mcpu= baseline" >&2; exit 1; }
for f in "$root"/sysroot/crt/*_32.c; do
  [[ -e $f ]] || continue
  clang --target=powerpc-ibm-aix -O1 "$mcpu32" -c "$f" \
    -o "$kit/sysroot/usr/lib/$(basename "${f%.c}" _32).o"
done

echo "aixkit: $kit  (add $kit/bin to PATH)"
