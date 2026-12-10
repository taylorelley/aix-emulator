#!/usr/bin/env bash
# Offline regression checks (no IBM media, no VM): verify the open sysroot
# against the committed ABI facts and build the runtime tests.
#   tools/check.sh          (after build-binutils, mksysroot, mkkit, build-libcxx)
set -uo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
sysroot="$root/build/sysroot"
fail=0

for spec in "$root"/sysroot/abi/*.spec; do
  name=$(basename "${spec%.spec}")
  facts="$root/sysroot/abi/$name.facts"
  [[ $name == *-init || ! -e "$facts" ]] && continue
  out=$(python3 -I "$root/tools/abicheck.py" "$spec" --sysroot "$sysroot" --expect "$facts" 2>&1); rc=$?
  res=$(tail -1 <<<"$out")
  # alltypes: 4 musl-internal types (__isoc_va_list, register_t) are absent on AIX.
  if (( rc == 0 )) || [[ $name == alltypes && $res == "165/169 match" ]]; then
    echo "ok   abi $name: $res"
  else
    echo "FAIL abi $name: $res"; grep DIFF <<<"$out" | head -5; fail=1
  fi
done

for spec in "$root"/sysroot/abi/*-init.spec; do
  name=$(basename "${spec%.spec}")
  if res=$(python3 -I "$root/tools/initcheck.py" "$spec" --sysroot "$sysroot" --expect "$root/sysroot/abi/$name.facts" | tail -1); then
    echo "ok   init $name: $res"
  else
    echo "FAIL init $name: $res"; fail=1
  fi
done

tsv=$(mktemp)
res=$(python3 -I "$root/tools/declcheck.py" --sysroot "$sysroot" --out "$tsv" 2>&1 | tail -1)
missing=$(awk -F'\t' '$3=="MISSING" && $2!="alloca"{print $2}' "$tsv" | tr '\n' ' ')
rm -f "$tsv"
if grep -q ' 0 headers failed to compile' <<<"$res" && [[ -z $missing ]]; then
  echo "ok   decls: $res"
else
  echo "FAIL decls: $res; declared but not provided by AIX: ${missing:-none}"; fail=1
fi

# NOTICE's binutils source offer must list exactly the patches the build applies.
patches=$(cd "$root/tools/patches" && ls binutils-*.patch | LC_ALL=C sort)
listed=$(sed -n 's/^ *- \(binutils-.*\.patch\)$/\1/p' "$root/NOTICE" | LC_ALL=C sort)
if [[ $patches == "$listed" ]]; then
  echo "ok   NOTICE patch list ($(wc -l <<<"$patches") patches)"
else
  echo "FAIL NOTICE patch list differs from tools/patches/binutils-*.patch"; fail=1
fi

if "$root/tests/runtime/build.sh" > /dev/null 2>&1; then
  echo "ok   runtime tests build ($(ls "$root/build/runtime" | wc -l) files)"
else
  echo "FAIL runtime tests do not build"; fail=1
fi
exit $fail
