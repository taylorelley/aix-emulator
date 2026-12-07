#!/usr/bin/env bash
# Build the PRIVATE reference sysroot from licensed AIX install media.
# Output goes to private/ (git-ignored). Never commit or redistribute it.
#
#   tools/mkref.sh ISO1 [ISO2 ...]
#
# Needs: python3, bffextract (cargo install bffextract).
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
priv="$root/private"
pkgs="$priv/packages"     # raw installp images, as copied off the media
sysroot="$priv/sysroot"   # extracted file tree
mkdir -p "$pkgs" "$sysroot"

# Filesets that define the programming interface.
filesets=(
  bos.adt.include bos.adt.lib bos.adt.libm bos.adt.syscalls
  bos.rte bos.rte.libc bos.rte.libpthreads bos.rte.libs bos.mp64 libc++.rte
  # bos.rte lives in the base "bos" image and carries the base libc.a and crt0.o;
  # the bos.rte.libc* .bff images on the disc are only update fragments.
)

command -v bffextract >/dev/null || { echo "bffextract not found (cargo install bffextract)" >&2; exit 1; }

for iso in "$@"; do
  toc="$pkgs/$(basename "$iso").toc"
  python3 -I "$here/isofs.py" get "$iso" /installp/ppc/.toc "$toc"
  for fs in "${filesets[@]}"; do
    # Every image on this disc that carries the fileset (base level and updates).
    python3 -I "$here/lpptoc.py" "$toc" --json | python3 -I -c '
import json, sys
want = sys.argv[1]
for p in json.load(sys.stdin):
    if any(f["name"] == want for f in p["filesets"]):
        print(p["image"])' "$fs" | sort -u | while read -r image; do
      out="$pkgs/$image"
      [[ -s "$out" ]] || { echo "copy  $image ($fs)"; python3 -I "$here/isofs.py" get "$iso" "/installp/ppc/$image" "$out"; }
    done
  done
done

# Extract base images first, then update (.bff) images so updates win.
# Each image's liblpp.a lists the links installp would create; several images
# share one liblpp.a path, so read it right after that image is unpacked.
links="$priv/links.tsv"
: > "$links"
for img in $(ls "$pkgs" | grep -v '\.toc$' | grep -v '\.bff$') $(ls "$pkgs" | grep '\.bff$' || true); do
  echo "unpack $img"
  bffextract -C "$sysroot" "$pkgs/$img" >/dev/null
  bffextract -t "$pkgs/$img" 2>/dev/null | grep -oE '\./usr/lpp/[^ ]+/liblpp\.a' | sort -u | while read -r lpp; do
    python3 -I "$here/lppinv.py" "$sysroot/${lpp#./}" >> "$links"
  done
done

# Symlinks stored in the images use absolute targets (/usr/..., /home, /), which
# would point at the HOST once extracted. Re-anchor every one inside the sysroot.
# Relative targets with excess "../" (harmless on AIX) would also escape.
python3 -I "$here/chroot-links.py" "$sysroot"

# Recreate links as relative symlinks inside the sysroot.
n=0
while IFS=$'\t' read -r link target; do
  [[ "$link" == /* && "$target" == /* ]] || continue
  dst="$sysroot$link"
  [[ -e "$dst" && ! -L "$dst" ]] && continue          # a real file already ships there
  mkdir -p "$(dirname "$dst")"
  ln -sfn "$(realpath -m --relative-to="$(dirname "$dst")" "$sysroot$target")" "$dst"
  n=$((n + 1))
done < <(sort -u "$links")
python3 -I "$here/chroot-links.py" "$sysroot"
echo "links: $n"

echo "reference sysroot: $sysroot"
