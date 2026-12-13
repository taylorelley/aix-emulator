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

# Task 3: running-libc import binding. The mini-loader resolves a loaded
# module's libc.a imports against the RUNNING libc's own exports (loader.c
# self_export). The table (name -> link-time value, plus the anchor the
# runtime delta is taken from) is generated from the module's own nm --
# but generating it changes the link layout (the table's rodata/data shifts
# the .data/.bss vaddrs), so iterate: nm -> generate -> re-link -> verify
# the baked values match the linked module, until they do. Binary sizes
# are stable after the first real table (same names/count; values are
# binary, not source text), so it converges; bounded at 3 passes. At the
# fixed point the baked values ARE the final layout's, so the runtime
# delta is zero and the table is self-consistent. Undefined symbols
# (kernel imports) and absolute (XO) symbols carry no in-range value and
# are left out -- neither is importable here.
cat > "$out/genexports.c" <<'STUBEOF'
struct aixlibc_xport { const char *name; unsigned long vaddr; };
const struct aixlibc_xport __aixlibc_xport[] = { { 0, 0 } };
const unsigned long __aixlibc_xport_anchor = 0;
const unsigned int __aixlibc_xport_count = 0;
STUBEOF
clang "${cflags[@]}" -c "$out/genexports.c" -o "$out/genexports.o" \
  || { echo "FAIL genexports stub"; exit 1; }
"$tc-ld" -b64 -bM:SRE -bnoentry -blibpath:/usr/lib:/lib -bI:"$out/unix.imp" -bE:"$out/exports" \
  -o "$out/shr_64.o" $(cat "$out/linkobjs") "$out/genexports.o" "$root/build/sysroot/usr/lib/libgcc.a" 2> "$out/link.log" \
  || { cat "$out/link.log"; exit 1; }
cat > "$out/genxport.py" <<'PYEOF'
import sys, struct
mode, out = sys.argv[1], sys.argv[2]

def load():
    # last occurrence wins: a global's TOC entry ('d') and the variable
    # itself ('b') share the name; the variable sorts later in nm order.
    addr = {}
    for line in open(out + '/syms.txt'):
        p = line.split()
        if len(p) >= 3:
            addr[p[2]] = int(p[0], 16)
    return addr

if mode == 'gen':
    addr = load()
    f = open(out + '/shr_64.o', 'rb')
    fhdr = f.read(24)
    assert struct.unpack('>H', fhdr[:2])[0] == 0x01F7
    nscns = struct.unpack('>H', fhdr[2:4])[0]
    opthdr = struct.unpack('>H', fhdr[16:18])[0]
    f.seek(24 + opthdr)
    ranges = []
    for i in range(nscns):
        s = f.read(72)
        flags = struct.unpack('>I', s[64:68])[0] & 0xffff
        if flags in (0x20, 0x40, 0x80):   # text, data, bss
            vaddr, size = struct.unpack('>QQ', s[16:32])
            ranges.append((vaddr, vaddr + size))
    f.close()
    names = sorted({l.split('#')[0].strip() for l in open(out + '/exports')} - {''})
    anchor = addr['__aix_export_anchor']
    rows = [(n, addr[n]) for n in names
            if n in addr and any(lo <= addr[n] < hi for lo, hi in ranges)]
    with open(out + '/genexports.c', 'w') as f:
        f.write('/* generated by libc/build.sh: the running-libc export table\n'
                ' * (task-3 import binding -- loader.c self_export). Names +\n'
                ' * link-time values from the module nm, sorted for binary\n'
                ' * search. Runtime address = vaddr + (&__aix_export_anchor\n'
                ' * - __aixlibc_xport_anchor); at the build fixed point the\n'
                ' * delta is zero. */\n')
        f.write('#define __AIXLIBC_XPORT_ANCHOR %#x\n' % anchor)
        f.write('struct aixlibc_xport { const char *name; unsigned long vaddr; };\n')
        f.write('const struct aixlibc_xport __aixlibc_xport[] = {\n')
        for n, v in rows:
            f.write('\t{ "%s", %#x },\n' % (n, v))
        f.write('};\n')
        f.write('const unsigned long __aixlibc_xport_anchor ='
                ' __AIXLIBC_XPORT_ANCHOR;\n')
        f.write('const unsigned int __aixlibc_xport_count ='
                ' sizeof(__aixlibc_xport) / sizeof(__aixlibc_xport[0]);\n')
elif mode == 'check':
    addr = load()
    baked_anchor, baked = None, {}
    for line in open(out + '/genexports.c'):
        if line.startswith('#define __AIXLIBC_XPORT_ANCHOR '):
            baked_anchor = int(line.split()[-1], 16)
        elif line.startswith('\t{ "'):
            body = line.strip()[1:-2]              # { "name", 0xval }, -> "name", 0xval
            n, v = body.rsplit('", ', 1)
            baked[n.strip().lstrip('"')] = int(v, 16)
    ok = baked_anchor == addr.get('__aix_export_anchor') \
        and all(v == addr.get(n) for n, v in baked.items())
    sys.exit(0 if ok else 1)
elif mode == 'assert':
    # task-3 minor (5): every name we export (the -bE list) is either in
    # the generated table or explicitly excluded with a reason (kernel
    # re-export / absolute millicode). An unexplained gap fails the
    # build -- the table must stay complete as the export list grows.
    table = set()
    for line in open(out + '/genexports.c'):
        if line.startswith('\t{ "'):
            body = line.strip()[1:-2]
            n, v = body.rsplit('", ', 1)
            table.add(n.strip().lstrip('"'))
    excluded = {}
    for path, reason in ((out + '/kdata', 'kernel data re-export (UA)'),
                         (out + '/kernel', 'kernel function re-export'),
                         (out + '/xo', 'absolute millicode (XO)')):
        try:
            for line in open(path):
                n = line.split('#')[0].strip()
                if n:
                    excluded[n] = reason
        except OSError:
            pass
    gaps, n_excl = [], 0
    for line in open(out + '/exports'):
        n = line.split('#')[0].strip()
        if not n or n in table:
            continue
        if n in excluded:
            n_excl += 1
        else:
            gaps.append(n)
    if gaps:
        print('export-table gaps (unexplained):', ' '.join(gaps[:20]))
        sys.exit(1)
    print('export table complete: %d entries, %d excluded (kernel/XO)'
          % (len(table), n_excl))
PYEOF
for xpass in 1 2 3; do
  "$tc-nm" "$out/shr_64.o" 2> /dev/null > "$out/syms.txt"
  python3 "$out/genxport.py" gen "$out" || { echo "FAIL genexports gen" >&2; exit 1; }
  clang "${cflags[@]}" -c "$out/genexports.c" -o "$out/genexports.o" \
    || { echo "FAIL genexports compile" >&2; exit 1; }
  "$tc-ld" -b64 -bM:SRE -bnoentry -blibpath:/usr/lib:/lib -bI:"$out/unix.imp" -bE:"$out/exports" \
    -o "$out/shr_64.o" $(cat "$out/linkobjs") "$out/genexports.o" "$root/build/sysroot/usr/lib/libgcc.a" 2> "$out/link.log" \
    || { cat "$out/link.log"; exit 1; }
  "$tc-nm" "$out/shr_64.o" 2> /dev/null > "$out/syms.txt"
  python3 "$out/genxport.py" check "$out" && break
  [ "$xpass" -eq 3 ] && { echo "genexports table did not converge in 3 passes" >&2; exit 1; }
done
python3 "$out/genxport.py" assert "$out" || exit 1

rm -f "$out/libc.a"
"$tc-ar" -X64 rc "$out/libc.a" "$out/shr_64.o" || exit 1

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

echo "libc.a(shr_64.o): $(wc -l < "$out/exports") exports, $(wc -l < "$out/missing") of AIX's not provided yet"
