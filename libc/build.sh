#!/usr/bin/env bash
# Build aixlibc: an open-source libc.a for AIX, from musl
# 1.2.6 sources (MIT) compiled against the AIX-layout headers of the open
# sysroot, with AIX-specific code in libc/src and the kernel boundary in
# libc/src/aix/syscall.c (AIX kernel calls imported from /unix).
#   libc/build.sh [--probe] [--target=TRIPLE]
#     --target=powerpc64-ibm-aix (default): build/libc/libc.a(shr_64.o)
#     --target=powerpc-ibm-aix:             build/libc32/libc.a(shr.o)
#         32-bit provides the FULL AIX export surface (M5 ruling 5): names
#         musl+glue do not define and the kernel does not pass through
#         become ENOSYS/empty stubs (docs/HANDOFF.md TODO 4), each
#         *(assumed)*. No libiconv/libpthreads at 32-bit yet.
#     --probe: compile everything, list failures
set -uo pipefail
export LC_ALL=C
root=$(cd "$(dirname "$0")/.." && pwd)
musl="$root/build/src/musl-1.2.6"
tc="$root/build/toolchain/bin/powerpc-ibm-aix7.2"
target=powerpc64-ibm-aix
for arg in "$@"; do
  case $arg in --target=*) target=${arg#--target=} ;; esac
done
case $target in
  powerpc64-ibm-aix)
    width=64; out="$root/build/libc"
    inc="$root/build/sysroot/usr/include"
    archinc=(-I"$root/libc/arch/aix")
    imp="$root/libc/unix.imp"
    exp="$root/sysroot/libs/libc.a/shr_64.o.exports"
    member=shr_64.o; arx=-X64; ldw=-b64
    ;;
  powerpc-ibm-aix)
    width=32; out="$root/build/libc32"
    inc="$root/build/sysroot/usr/include32"
    archinc=(-I"$root/libc/arch/aix32" -I"$root/libc/arch/aix")
    imp="$root/libc/unix.imp32"
    exp="$root/sysroot/libs/libc.a/shr.o.exports"
    member=shr.o; arx=; ldw=
    ;;
  *) echo "libc/build.sh: unsupported --target=$target" >&2; exit 1 ;;
esac
stage="$out/musl"
[[ -d "$musl/src" ]] || { echo "run tools/import-musl.sh first" >&2; exit 1; }
[[ -d "$inc" ]] || { echo "run tools/mksysroot.sh first" >&2; exit 1; }

mkdir -p "$out/obj"
# Stage: musl's src/ beside an include/ that is the AIX header tree, so musl's
# "../../include/x.h" wrappers pick up AIX layouts.
rm -rf "$stage" && mkdir -p "$stage"
cp -a "$musl/src" "$stage/src"
cp -a "$musl/arch/generic" "$stage/generic"
cp -a "$inc" "$stage/include"
# Inside libc only: FILE is musl's own stream object (programs see AIX's
# 88-byte FILE, which src/aix/stdio.c maps onto it), pthread_t is a pointer,
# and headers AIX lacks come from musl.
sed -i -e 's/^struct _IO_FILE { unsigned char \*_ptr;/struct __aix_FILE { unsigned char *_ptr;/' \
       -e 's/^typedef unsigned int pthread_t;/typedef struct __pthread * pthread_t;/' "$stage/include/bits/alltypes.h"
sed -i -e 's/^extern FILE _iob\[\];/extern FILE *const stdin, *const stdout, *const stderr;/' \
       -e 's/^#define stdin  (&_iob\[0\])/#define stdin (stdin)/' \
       -e 's/^#define stdout (&_iob\[1\])/#define stdout (stdout)/' \
       -e 's/^#define stderr (&_iob\[2\])/#define stderr (stderr)/' "$stage/include/stdio.h"
cp -a --update=none "$musl/include/." "$stage/include/"
# pthread cleanup handlers, as block macros (libc is single-threaded inside)
sed -i -e 's|^void pthread_cleanup_push(void (\*)(void \*), void \*);|#define pthread_cleanup_push(f, x) do { void (*__cf)(void *) = (f); void *__cx = (x);|' \
       -e 's|^void pthread_cleanup_pop(int);|#define pthread_cleanup_pop(r) if (r) __cf(__cx); } while (0)|' "$stage/include/pthread.h"

# FILE renames (aix/stdio.list.h) and the musl stdio patches they need.
sed -n 's/^[FVO](\([^,]*, \)\{0,1\}\([A-Za-z_0-9]*\),.*/\2/p; s/^R(\(.*\))$/\1/p' "$root/libc/src/aix/stdio.list.h" \
  | sed 's/.*/#define & __m_&/' > "$out/rename.h"
python3 -I "$root/libc/patch-stage.py" "$stage" "$out/rename.h"

cflags=(--target="$target" -std=c99 -nostdinc -ffreestanding -fno-builtin
        -fno-common -O2 -D_XOPEN_SOURCE=700 -D__aixlibc__
        -Wno-everything
        "${archinc[@]}" -I"$root/libc/src/aix" -I"$out" -include "$root/libc/src/aix/prelude.h" -I"$stage/src/include"
        -I"$stage/src/internal" -I"$stage/include" -idirafter "$stage/generic"
        -isystem "$(clang -print-resource-dir)/include")
# 32-bit codegen baseline: -mcpu=604 (Book-A, pre-isel). clang's DEFAULT
# powerpc-ibm-aix (32-bit) emits isel/isellt-family instructions (ISA 2.06+)
# for branchless-select patterns; qemu-ppc's 32-bit CPUs (604/740/750) are
# pre-isel Book-A and SIGILL on them (M5 task 5). -mcpu=604 lowers those
# patterns to mr/bclr, which every Book-A core executes. The baseline changes
# the INSTRUCTIONS, not the ABI: the export surface is unaffected. The 64-bit
# path keeps its default (qemu-ppc64 is POWER8-class and implements isel).
[[ $width == 32 ]] && cflags+=(-m32 -mcpu=604)

# Source list: musl's, with files under libc/src overriding the same path,
# plus libc/src/aix/*.c.
skip='^(ldso|linux|thread|aio|mq|ipc|sched|malloc/oldmalloc|math|complex|fenv|stat/statx\.c)'
mapfile -t files < <(cd "$stage/src" && find . -name '*.c' | sed 's|^\./||' \
  | grep -v '/.*/' | grep -Ev "$skip" | sort)
for f in "${files[@]}"; do
  if [[ -e "$root/libc/src/$f" ]]; then echo "$root/libc/src/$f"; else echo "$stage/src/$f"; fi
done > "$out/sources"
ls "$root"/libc/src/aix/*.c >> "$out/sources"
ls "$stage"/src/malloc/mallocng/*.c >> "$out/sources"
echo "$stage/src/ipc/ftok.c" >> "$out/sources"
# The few math functions AIX's libc exports, and what printf/strtod need.
for m in fabs fabsl copysign copysignl fmod fmodl frexp frexpl scalbn scalbnl ldexpl modf modfl rint; do
  echo "$stage/src/math/$m.c"
done >> "$out/sources"
rm -rf "$out/obj" && mkdir -p "$out/obj"
export out root; printf '%s\0' "${cflags[@]}" > "$out/cflags"
compile() {
  mapfile -d '' cf < "$out/cflags"
  local src=$1 rel o extra=()
  rel=${src#"$out/musl/src/"}; rel=${rel#"$root/libc/src/"}
  o="$out/obj/${rel//\//_}.o"
  [[ $rel == aix/stdio.c ]] && extra=(-DAIXLIBC_STDIO_C)
  # overrides see the private headers of the musl directory they replace
  [[ $src == "$root/libc/src/"* ]] && extra+=(-I"$out/musl/src/$(dirname "$rel")")
  clang "${cf[@]}" "${extra[@]}" -c "$src" -o "$o" 2> "$o.log" || { echo "FAIL $rel"; cat "$o.log"; }
}
export -f compile
xargs -a "$out/sources" -P "$(nproc)" -I{} bash -c 'compile {}' > "$out/failures.log"
fail=$(grep -c '^FAIL' "$out/failures.log")
echo "compiled $(wc -l < "$out/sources") files, $fail failed (see $out/failures.log)"
[[ ${1:-} == --probe ]] && exit 0
[[ $fail == 0 ]] || exit 1

# clang lowers block copies/clears to the AIX millicode names (64-bit:
# ___memmove64/___bzero64; 32-bit: the unsuffixed ___memmove/___bzero -- M5
# survey area 2). libc re-exports the kernel's millicode (absolute addresses)
# for programs. At 64-bit, libc's own calls are renamed to private copies
# (aix/millicode.c). At 32-bit there is NO rename: binutils 2.47's objcopy
# corrupts XCOFF32 objects on every rewrite (measured, M5 task 3 -- even a
# plain copy corrupts a .data section symbol's name offset, after which ld
# fails with "error adding symbols: no error"). The rename is not needed:
# libc's own .___memmove/.___bzero references resolve against the kernel
# millicode XO imports generated below -- the same way IBM's own shr.o uses
# them (its ___memmove/___bzero XO exports ARE those imports).
if [[ $width == 64 ]]; then
  for o in "$out"/obj/*.o; do
    if "$tc-nm" "$o" 2>/dev/null | grep -q ' U \.___\(memmove\|bzero\)64$'; then
      "$tc-objcopy" --redefine-sym .___memmove64=.__aixlibc_memmove64 --redefine-sym ___memmove64=__aixlibc_memmove64 \
                    --redefine-sym .___bzero64=.__aixlibc_bzero64 --redefine-sym ___bzero64=__aixlibc_bzero64 "$o"
    fi
  done
fi

# Link libc.a($member). Exports: every name AIX's libc exports that we either
# define or pass through from the kernel ($imp), nothing else -- at 32-bit
# the remainder becomes ENOSYS/empty stubs (ruling 5) instead of "missing".
rm -f "$out/libmusl.a"
"$tc-ar" $arx rcs "$out/libmusl.a" "$out"/obj/*.o
awk '!/^#/ {print $1}' "$imp" | sort -u > "$out/kernel"
awk '!/^#/{print $1}' "$exp" | sort -u > "$out/aix-exports"
# Kernel millicode: absolute (XO) symbols, imported at their addresses and
# re-exported; programs import them from libc by name.
grep ' XO ' "$exp" | awk '{print $1}' | sort -u > "$out/xo"
# Objects that define a kernel pass-through name are left out (the kernel's
# own call is exported instead, as AIX does).
: > "$out/linkobjs"; : > "$out/dropped"
for o in "$out"/obj/*.o; do
  if "$tc-nm" -g --defined-only -P "$o" 2>/dev/null | awk '{print $1}' | grep -qxFf "$out/kernel"; then
    echo "$(basename "$o")" >> "$out/dropped"
  else
    echo "$o" >> "$out/linkobjs"
  fi
done
# Kernel functions are imported as system calls (storage class SV3264, as in
# AIX's libc); kernel data (the UA exports, e.g. errno) as plain symbols.
grep ' UA' "$exp" | awk '{print $1}' | sort -u > "$out/kdata"
# Millicode goes under a bare "#!": absolute imports bound to no module, as in
# AIX's libc (AIX's loader checks an address against /unix's if one is named).
{ echo '#!'; grep ' XO ' "$exp" | awk '{print $1, $3}'
  echo '#! /unix'
  grep -v '^#' "$imp" | while read -r n; do
    if grep -qxF "$n" "$out/kdata"; then echo "$n"; else echo "$n syscall3264"; fi
  done; } > "$out/unix.imp"
"$tc-nm" -g --defined-only -P $(cat "$out/linkobjs") 2>/dev/null | awk '{print $1}' | sort -u > "$out/defined"
sort -u "$out/defined" "$out/kernel" "$out/xo" | comm -12 - "$out/aix-exports" > "$out/exports"
comm -23 "$out/aix-exports" "$out/exports" > "$out/missing"
if [[ $width == 32 ]]; then
  # Ruling 5: the FULL 3341-name export surface. What musl+aixlibc neither
  # defines nor passes through from the kernel becomes a stub (docs/HANDOFF.md
  # TODO 4: "returning ENOSYS or empty results is acceptable where behaviour
  # is undocumented"). Every stub is *(assumed)*: never confirmed against AIX.
  stubinfo=$(python3 -I - "$exp" "$out/missing" "$out/stubs.c" <<'PY'
import sys
exp, missing, dst = sys.argv[1:4]
cls = {}
for line in open(exp, encoding='latin1'):
    f = line.split('#', 1)[0].split()
    if f:
        cls[f[0]] = f[1] if len(f) > 1 else 'DS'
names = [l.split('#', 1)[0].split() for l in open(missing)]
names = [f[0] for f in names if f]
out = ['/* generated by libc/build.sh (--target=powerpc-ibm-aix): (assumed)',
       ' * ENOSYS/empty stubs for the AIX libc.a(shr.o) export surface that',
       ' * musl+aixlibc does not provide and the kernel does not pass through',
       ' * (M5 ruling 5; docs/HANDOFF.md TODO 4). Each is *(assumed)*: the',
       ' * real AIX behaviour of these names was never measured. */',
       '#include "kernel.h"',
       '#include <errno.h>']
nf = nd = 0
for n in names:
    if cls.get(n) == 'DS':
        out.append('long %s(void) { __k_errno = ENOSYS; return -1; }' % n)
        nf += 1
    else:
        out.append('char %s[64] = {0};  /* (assumed) empty placeholder */' % n)
        nd += 1
open(dst, 'w').write('\n'.join(out) + '\n')
print('%d ENOSYS functions, %d empty data objects' % (nf, nd))
PY
) || { echo "stub generation failed" >&2; exit 1; }
  echo "stubs ($member surface): $stubinfo"
  clang "${cflags[@]}" -c "$out/stubs.c" -o "$out/stubs.o" 2> "$out/stubs.log" \
    || { echo "FAIL stubs"; cat "$out/stubs.log"; exit 1; }
  echo "$out/stubs.o" >> "$out/linkobjs"
  "$tc-nm" -g --defined-only -P $(cat "$out/linkobjs") 2>/dev/null | awk '{print $1}' | sort -u > "$out/defined"
  sort -u "$out/defined" "$out/kernel" "$out/xo" | comm -12 - "$out/aix-exports" > "$out/exports"
  comm -23 "$out/aix-exports" "$out/exports" > "$out/missing"
fi
cat "$root/libc/private.exports" >> "$out/exports"
# 64-bit: libgcc.a (compiler-rt builtins) satisfies the objects' builtin
# references. 32-bit: the sysroot libgcc.a is 64-bit-only (built with
# --target=powerpc64-ibm-aix), and 32-bit objects reference the 64-bit
# division builtins (musl's strftime, the clock code: __divdi3/__moddi3/
# __udivdi3, which pull in __udivmoddi4). Compile those four from the same
# compiler-rt sources (Apache-2.0 WITH LLVM-exception) at 32-bit and link
# them into shr.o; they stay internal (not in the export list), as builtins
# are at 64-bit. A 32-bit PROGRAM referencing these still needs a 32-bit
# libgcc (M5 follow-up; the kit's libgcc.a is 64-bit-only).
libs=("$root/build/sysroot/usr/lib/libgcc.a")
if [[ $width == 32 ]]; then
  crt=""
  for d in "$root"/build/src/compiler-rt-*.src/lib/builtins; do
    [[ -d "$d" ]] && crt="$d" && break
  done
  [[ -n "$crt" ]] || { echo "run tools/build-compiler-rt.sh first (32-bit builtins)" >&2; exit 1; }
  libs=()
  for b in divdi3 moddi3 udivdi3 udivmoddi4; do
    clang --target="$target" -m32 -O2 -fno-builtin -isysroot "$root/build/sysroot" \
      -w -DCOMPILER_RT_HAS_FLOAT16=0 -c "$crt/$b.c" -o "$out/builtin_$b.o" \
      || { echo "FAIL builtin $b"; exit 1; }
    libs+=("$out/builtin_$b.o")
  done
fi
"$tc-ld" $ldw -bM:SRE -bnoentry -blibpath:/usr/lib:/lib -bI:"$out/unix.imp" -bE:"$out/exports" \
  -o "$out/$member" $(cat "$out/linkobjs") "${libs[@]}" 2> "$out/link.log" \
  || { cat "$out/link.log"; exit 1; }
rm -f "$out/libc.a"
"$tc-ar" $arx rc "$out/libc.a" "$out/$member" || exit 1

if [[ $width == 64 ]]; then
# libiconv.a(shr4_64.o): iconv_open/iconv/iconv_close over libc's iconv.
clang "${cflags[@]}" -c "$root/libc/iconv/shr4_64.c" -o "$out/iconv.o" || exit 1
printf '#! libc.a(shr_64.o)\n__aixlibc_iconv_open\n__aixlibc_iconv\n__aixlibc_iconv_close\n' > "$out/iconv.imp"
printf 'iconv_open\niconv\niconv_close\n' > "$out/iconv.exp"
"$tc-ld" -b64 -bM:SRE -bnoentry -bI:"$out/iconv.imp" -bE:"$out/iconv.exp" -o "$out/shr4_64.o" "$out/iconv.o" || exit 1
rm -f "$out/libiconv.a"
"$tc-ar" -X64 rc "$out/libiconv.a" "$out/shr4_64.o" || exit 1

# libpthreads.a(shr_xpg5_64.o): the pthread API over libc's private symbols.
# set -e is off (above): every step guards itself, so a failed link stops the
# build before the old archive is removed.
clang "${cflags[@]}" -c "$root/libc/pthread/shr_xpg5_64.c" -o "$out/pthread.o" || exit 1
# __n_pthreads/__multi_threaded are re-exported, not defined here: a program
# linked -lpthreads has crt0's __n_pthreads reference bound to this module
# (the link-time stub archive exports it), and the real AIX loader FAILS
# resolution when the module does not export it (observed on AIX 7.2 TL4
# SP2: "Symbol __n_pthreads (number 21) is not exported from dependent
# module .../libpthreads.a[shr_xpg5_64.o]"). Import both from libc.a(shr_64.o)
# and list them in the export file -- the standard XCOFF re-export (the same
# mechanism libc uses for its kernel imports), so libc keeps the single
# instances.
{ echo '#! libc.a(shr_64.o)'; grep '^__aixlibc_pthread_' "$root/libc/private.exports"
  printf '__n_pthreads\n__multi_threaded\n'; } > "$out/pthread.imp"
comm -12 <(sort "$root/libc/pthread/implemented.exports") \
         <(awk '!/^#/{print $1}' "$root/sysroot/libs/libpthreads.a/shr_xpg5_64.o.exports" | sort -u) > "$out/pthread.exp"
printf '__pth_init\n__pthread\n__n_pthreads\n__multi_threaded\n' >> "$out/pthread.exp"
"$tc-ld" -b64 -bM:SRE -bnoentry -bI:"$out/pthread.imp" -bE:"$out/pthread.exp" -o "$out/shr_xpg5_64.o" "$out/pthread.o" || exit 1
rm -f "$out/libpthreads.a"
"$tc-ar" -X64 rc "$out/libpthreads.a" "$out/shr_xpg5_64.o" || exit 1
else
  echo "libiconv.a/libpthreads.a: 64-bit only for now (M5 task 3: 32-bit builds libc.a($member) only)"
fi

echo "libc.a($member): $(wc -l < "$out/exports") exports, $(wc -l < "$out/missing") of AIX's not provided yet"
