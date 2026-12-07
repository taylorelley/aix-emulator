#!/usr/bin/env bash
# Conformance test: for each test program, link it twice with the same open crt0
#   ref  - against IBM's real libraries (private reference, never committed)
#   open - against the aixkit open sysroot (stub archives from export lists)
# and require an identical dynamic-link interface (loader imports, classes, modules).
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
tc="$root/build/toolchain/bin/powerpc-ibm-aix7.2"
ref="$root/private/sysroot/usr/ccs/lib"
open="$root/build/sysroot/usr/lib"
out="$root/build/linktest"
priv="$root/private/linktest"
mkdir -p "$out" "$priv/lib"

[[ -d "$open" ]] || { echo "run tools/mksysroot.sh first" >&2; exit 1; }

# Reference libraries: the complete archives copied from the installed AIX VM
# (vm/fetch-ref.sh) when present, else the TL4 media's update members.
rm -f "$priv/lib/libc.a" "$priv/lib/libpthreads.a"
if [[ -e "$root/private/vm-ref/libc.a" ]]; then
  ln -sf "$root/private/vm-ref/libc.a" "$priv/lib/libc.a"
  ln -sf "$root/private/vm-ref/libpthreads.a" "$priv/lib/libpthreads.a"
else
  "$tc-ar" -X64 rc "$priv/lib/libc.a" "$ref"/inst_updt/libc.a/{shr,aio,posix_aio,pse,pty}_64.o 2>/dev/null
  ln -sf "$ref/libpthreads.a" "$priv/lib/libpthreads.a"
fi

ldflags=(-b64 -e __start -blibpath:/usr/lib:/lib -bpT:0x100000000 -bpD:0x110000000)
crt0="$open/crt0_64.o"
fail=0

for prog in "$here"/progs/*.c; do
  name=$(basename "${prog%.c}")
  libs=$(sed -n 's|^/\* libs: \(.*\) \*/$|\1|p' "$prog")
  clang --target=powerpc64-ibm-aix -O1 -c "$prog" -o "$out/$name.o"
  "$tc-ld" "${ldflags[@]}" -o "$out/$name.ref"  "$crt0" "$out/$name.o" -L"$priv/lib" $libs -lc
  "$tc-ld" "${ldflags[@]}" -o "$out/$name.open" "$crt0" "$out/$name.o" -L"$open"      $libs -lc
  if python3 -I - "$root/tools" "$out/$name.ref" "$out/$name.open" <<'EOF'
import sys
sys.path.insert(0, sys.argv[1])
import xcoffdump as x
def iface(f):
    is64, ids, syms = x.loader(open(f, 'rb').read())
    return is64, ids, sorted((s['name'], s['type'], s['class'], s['ifile']) for s in syms)
ref, opn = iface(sys.argv[2]), iface(sys.argv[3])
if not (ref[0] and opn[0]):
    sys.exit('not XCOFF64')
if ref != opn:
    for r, o in zip(ref[2], opn[2]):
        if r != o:
            print('   ref :', r, '\n   open:', o)
    sys.exit(1)
print(f"   {len(opn[2])} loader symbols, modules {opn[1][1:]}")
EOF
  then echo "PASS $name"; else echo "FAIL $name"; fail=1; fi
done
exit $fail
