#!/usr/bin/env bash
# Build aixlibc: an open-source libc.a(shr_64.o) for 64-bit AIX, from musl
# 1.2.6 sources (MIT) compiled against the AIX-layout headers of the open
# sysroot, with AIX-specific code in libc/src and the kernel boundary in
# libc/src/aix/syscall.c (AIX kernel calls imported from /unix).
#   libc/build.sh [--probe]      --probe: compile everything, list failures
set -uo pipefail
export LC_ALL=C
root=$(cd "$(dirname "$0")/.." && pwd)
musl="$root/build/src/musl-1.2.6"
out="$root/build/libc"
stage="$out/musl"
inc="$root/build/sysroot/usr/include"
tc="$root/build/toolchain/bin/powerpc-ibm-aix7.2"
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

cflags=(--target=powerpc64-ibm-aix -std=c99 -nostdinc -ffreestanding -fno-builtin
        -fno-common -O2 -D_XOPEN_SOURCE=700 -D__aixlibc__
        -Wno-everything
        -I"$root/libc/arch/aix" -I"$root/libc/src/aix" -I"$out" -include "$root/libc/src/aix/prelude.h" -I"$stage/src/include"
        -I"$stage/src/internal" -I"$stage/include" -idirafter "$stage/generic"
        -isystem "$(clang -print-resource-dir)/include")

# Source list: musl's, with files under libc/src overriding the same path,
# plus libc/src/aix/*.c.
skip='^(ldso|linux|thread|aio|mq|ipc|sched|malloc/oldmalloc|math|complex|fenv|stat/statx\.c)'
# Users and groups come from the built-in table in src/aix/users.c, not from
# musl's file readers: those six are left out, so no libc path opens
# /etc/passwd or /etc/group (and musl's definitions cannot compete with
# users.c's -- the link takes an explicit object list, so a duplicate would
# be a link error, not a precedence rule).
drop='^passwd/(getpw|getgr)(ent|_a|_r)\.c$'
mapfile -t files < <(cd "$stage/src" && find . -name '*.c' | sed 's|^\./||' \
  | grep -v '/.*/' | grep -Ev "$skip|$drop" | sort)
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

# clang lowers block copies/clears to the millicode names ___memmove64 and
# ___bzero64. libc re-exports the kernel's millicode (absolute addresses) for
# programs, so its own calls are renamed to private copies (aix/millicode.c).
for o in "$out"/obj/*.o; do
  if "$tc-nm" "$o" 2>/dev/null | grep -q ' U \.___\(memmove\|bzero\)64$'; then
    "$tc-objcopy" --redefine-sym .___memmove64=.__aixlibc_memmove64 --redefine-sym ___memmove64=__aixlibc_memmove64 \
                  --redefine-sym .___bzero64=.__aixlibc_bzero64 --redefine-sym ___bzero64=__aixlibc_bzero64 "$o"
  fi
done

# Link libc.a(shr_64.o). Exports: every name AIX's libc exports that we either
# define or pass through from the kernel (libc/unix.imp), nothing else.
rm -f "$out/libmusl.a"
"$tc-ar" -X64 rcs "$out/libmusl.a" "$out"/obj/*.o
awk '!/^#/ {print $1}' "$root/libc/unix.imp" | sort -u > "$out/kernel"
awk '{print $1}' "$root/sysroot/libs/libc.a/shr_64.o.exports" | sort -u > "$out/aix-exports"
# Kernel millicode: absolute (XO) symbols, imported at their addresses and
# re-exported; programs import them from libc by name.
grep ' XO ' "$root/sysroot/libs/libc.a/shr_64.o.exports" | awk '{print $1}' | sort -u > "$out/xo"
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
grep ' UA' "$root/sysroot/libs/libc.a/shr_64.o.exports" | awk '{print $1}' | sort -u > "$out/kdata"
# Millicode goes under a bare "#!": absolute imports bound to no module, as in
# AIX's libc (AIX's loader checks an address against /unix's if one is named).
{ echo '#!'; grep ' XO ' "$root/sysroot/libs/libc.a/shr_64.o.exports" | awk '{print $1, $3}'
  echo '#! /unix'
  grep -v '^#' "$root/libc/unix.imp" | while read -r n; do
    if grep -qxF "$n" "$out/kdata"; then echo "$n"; else echo "$n syscall3264"; fi
  done; } > "$out/unix.imp"
"$tc-nm" -g --defined-only -P $(cat "$out/linkobjs") 2>/dev/null | awk '{print $1}' | sort -u > "$out/defined"
sort -u "$out/defined" "$out/kernel" "$out/xo" | comm -12 - "$out/aix-exports" > "$out/exports"
comm -23 "$out/aix-exports" "$out/exports" > "$out/missing"
cat "$root/libc/private.exports" >> "$out/exports"
"$tc-ld" -b64 -bM:SRE -bnoentry -blibpath:/usr/lib:/lib -bI:"$out/unix.imp" -bE:"$out/exports" \
  -o "$out/shr_64.o" $(cat "$out/linkobjs") "$root/build/sysroot/usr/lib/libgcc.a" 2> "$out/link.log" \
  || { cat "$out/link.log"; exit 1; }
rm -f "$out/libc.a"
"$tc-ar" -X64 rc "$out/libc.a" "$out/shr_64.o"

# libiconv.a(shr4_64.o): iconv_open/iconv/iconv_close over libc's iconv.
clang "${cflags[@]}" -c "$root/libc/iconv/shr4_64.c" -o "$out/iconv.o"
printf '#! libc.a(shr_64.o)\n__aixlibc_iconv_open\n__aixlibc_iconv\n__aixlibc_iconv_close\n' > "$out/iconv.imp"
printf 'iconv_open\niconv\niconv_close\n' > "$out/iconv.exp"
"$tc-ld" -b64 -bM:SRE -bnoentry -bI:"$out/iconv.imp" -bE:"$out/iconv.exp" -o "$out/shr4_64.o" "$out/iconv.o"
rm -f "$out/libiconv.a"
"$tc-ar" -X64 rc "$out/libiconv.a" "$out/shr4_64.o"

# libpthreads.a(shr_xpg5_64.o): the pthread API over libc's private symbols.
clang "${cflags[@]}" -c "$root/libc/pthread/shr_xpg5_64.c" -o "$out/pthread.o"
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
"$tc-ld" -b64 -bM:SRE -bnoentry -bI:"$out/pthread.imp" -bE:"$out/pthread.exp" -o "$out/shr_xpg5_64.o" "$out/pthread.o"
rm -f "$out/libpthreads.a"
"$tc-ar" -X64 rc "$out/libpthreads.a" "$out/shr_xpg5_64.o"

echo "libc.a(shr_64.o): $(wc -l < "$out/exports") exports, $(wc -l < "$out/missing") of AIX's not provided yet"
