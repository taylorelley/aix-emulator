#!/usr/bin/env bash
# Assemble AIX C headers for both widths:
#   1. musl include/                         (third_party/musl, pristine)
#   2. musl arch/generic/bits, then arch/powerpc64/bits
#   3. sysroot/include-aix/                  (AIX overlay: our files and modified copies)
#      then sysroot/abi/macros.facts values applied to every #define
#   4. bits/alltypes.h generated with musl's mkalltypes.sed from the overlay's
#      bits/alltypes.h.in, width-preprocessed for the requested target
#   tools/mkheaders.sh [OUT64] [OUT32]
#
# OUT64 defaults to build/sysroot/usr/include. OUT32 defaults to OUT64 with a
# trailing "32" (build/sysroot/usr/include32 by default). The 64-bit tree is
# the existing public layout; the 32-bit tree is staged beside it.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
musl="$root/third_party/musl"
aix="$root/sysroot/include-aix"
out64=${1:-$root/build/sysroot/usr/include}
out32=${2:-${out64}32}

generate_headers() {
  out=$1
  width=$2

  rm -rf "$out"
  mkdir -p "$out/bits"
  cp -a "$musl/include/." "$out/"
  cp -a "$musl/arch/generic/bits/." "$out/bits/"
  cp -a "$musl/arch/powerpc64/bits/." "$out/bits/"
  # Hand-written overlay files, then AIX values for musl's macros (measured facts),
  # applied to the whole tree so overlay copies of musl headers get them too.
  [[ -d "$aix" ]] && cp -a "$aix/." "$out/"
  # The 32-bit setjmp representation differs from musl's powerpc64 __int128
  # form. Keep the 64-bit tree byte-identical by restoring that header there.
  if [[ "$width" == 64 ]]; then
    cp -a "$musl/arch/powerpc64/bits/setjmp.h" "$out/bits/setjmp.h"
  fi
  # AIX struct layouts replace musl's definitions (sysroot/include-aix/structs, not copied as headers).
  rm -rf "$out/structs"
  [[ -d "$aix/structs" ]] && python3 -I "$root/tools/structfacts.py" apply "$aix/structs" "$out"
  facts="$root/sysroot/abi/macros.facts"
  [[ -e "$facts" ]] && python3 -I "$root/tools/macrofacts.py" apply "$facts" "$out"

  # AIX defines NULL as an integer constant (0) in C++, and AIX-targeted C++
  # code relies on that (e.g. passing NULL as an integer); musl uses nullptr.
  grep -rl '^#define NULL nullptr' "$out" | xargs -r sed -i 's|^#define NULL nullptr$|#define NULL 0L /* AIX: integer null in C++ (aixkit) */|'

  # Remove declarations of functions AIX does not provide (include-aix/UNDECLARE).
  [[ -e "$aix/UNDECLARE" ]] && python3 -I "$root/tools/undeclare.py" apply "$aix/UNDECLARE" "$out"
  rm -f "$out/UNDECLARE"

  # Drop Linux/glibc-only musl headers AIX does not have (include-aix/REMOVE).
  if [[ -e "$aix/REMOVE" ]]; then
    grep -v '^#' "$aix/REMOVE" | while read -r h; do [[ -n "$h" ]] && rm -f "$out/$h"; done
    rm -f "$out/REMOVE"
  fi

  arch_in="$out/bits/alltypes.h.in"
  width_in="$out/bits/alltypes.h.width"
  # Select the template's __64BIT__ branch without running the full C
  # preprocessor: the 64-bit output must remain byte-identical, including the
  # template's explanatory comment and #ifndef __cplusplus guard.
  python3 -I - "$arch_in" "$width" "$width_in" <<'PY'
import sys
src, width, dst = sys.argv[1], sys.argv[2], sys.argv[3]
lines = open(src, encoding='utf-8').read().splitlines(keepends=True)
try:
    start = lines.index('#ifdef __64BIT__\n')
except ValueError:
    sys.exit(f'{src}: missing top-level #ifdef __64BIT__')
prefix = lines[:start]
branch = []
depth = 0
seen_else = False
for line in lines[start + 1:]:
    stripped = line.lstrip()
    if depth == 0 and line == '#else\n':
        seen_else = True
        continue
    if depth == 0 and line == '#endif\n':
        break
    is_if = stripped.startswith('#if')
    is_endif = stripped.startswith('#endif')
    if is_if:
        depth += 1
    if not ((not seen_else and width == '32') or (seen_else and width == '64')):
        branch.append(line)
    if is_endif:
        depth -= 1
else:
    sys.exit(f'{src}: unterminated __64BIT__ branch')
if width == '64' and not branch:
    sys.exit(f'{src}: empty 64-bit branch')
if width == '32' and not seen_else:
    sys.exit(f'{src}: missing 32-bit #else branch')
open(dst, 'w', encoding='utf-8').write(''.join(prefix + branch))
PY
  sed -f "$musl/tools/mkalltypes.sed" "$width_in" "$musl/include/alltypes.h.in" > "$out/bits/alltypes.h"
  rm -f "$width_in" "$out"/bits/*.in "$out"/alltypes.h.in

  if [[ "$width" == 32 ]]; then
    # The measured 32-bit stat layout has a 4-byte st_size at +28 and no
    # 64-bit size split (sysroot/abi/abi32/stat.facts). The shared 64-bit
    # bits/stat.h source is intentionally left unchanged; select this layout
    # only in the 32-bit tree.
    cat > "$out/bits/stat.h" <<'EOF'
/* AIX 32-bit struct stat: measured 116 bytes, st_size at +28 (4 bytes).
 * Source: sysroot/abi/abi32/stat.facts (AIX 7.2 TL4 SP2). */
struct st_timespec {
	time_t tv_sec;
	int tv_nsec;
};

struct stat {
	dev_t st_dev;
	ino_t st_ino;
	mode_t st_mode;
	nlink_t st_nlink;
	unsigned short st_flag;
	uid_t st_uid;
	gid_t st_gid;
	dev_t st_rdev;
	off_t st_size;
	struct st_timespec st_atim;
	struct st_timespec st_mtim;
	struct st_timespec st_ctim;
	blksize_t st_blksize;
	blkcnt_t st_blocks;
	int st_vfstype;
	unsigned int st_vfs;
	unsigned int st_type;
	unsigned int st_gen;
	unsigned int st_reserved[9];
};

#define st_atime_n st_atim.tv_nsec
#define st_mtime_n st_mtim.tv_nsec
#define st_ctime_n st_ctim.tv_nsec

/* statx flavor selectors measured in sysroot/abi/abi32/stat.facts. */
#define STX_NORMAL 0x00
#define STX_64 0x08
#define STX_64X 0x10
EOF

    # The public AIX header uses the measured 32-bit representation too, not
    # only the standalone bits/setjmp.h checked by the header sweep.
    python3 -I - "$out/setjmp.h" <<'PY'
import sys
path = sys.argv[1]
old = """/* AIX: jmp_buf and sigjmp_buf are arrays of 85 longs (680 bytes, 8-aligned),
 * measured against AIX 7.2 headers (aixkit). Contents are private to
 * libc.a(setjmp_64.o). */
typedef long jmp_buf[85];
"""
new = """/* AIX: jmp_buf and sigjmp_buf are arrays of 64 ints (256 bytes, 4-aligned),
 * measured against AIX 7.2 32-bit headers and runtime
 * (sysroot/abi/abi32/setjmp.facts). Contents are private to
 * libc.a(setjmp.o). */
typedef int jmp_buf[64];
"""
text = open(path, encoding='utf-8').read()
if old not in text:
    sys.exit(f'{path}: unexpected 64-bit jmp_buf block')
open(path, 'w', encoding='utf-8').write(text.replace(old, new, 1))
PY
  fi

  echo "headers: $out ($(find "$out" -name '*.h' | wc -l) files, ${width}-bit)"
}

generate_headers "$out64" 64
generate_headers "$out32" 32