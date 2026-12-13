#!/usr/bin/env bash
# Build the aixemu loader (Linux ppc64 big-endian ELFv1, freestanding) into
# build/aixemu/. Needs clang and build/toolchain-linux (tools/build-binutils-linux.sh).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out="$root/build/aixemu"
ld="$root/build/toolchain-linux/bin/powerpc64-linux-gnu-ld"
[[ -x "$ld" ]] || "$root/tools/build-binutils-linux.sh" >/dev/null
mkdir -p "$out"
cflags=(--target=powerpc64-linux-gnu -mabi=elfv1 -mcpu=power8 -O2 -g -ffreestanding -fno-builtin
        -fno-stack-protector -fno-pic -Wall -Wextra -Wno-unused-parameter -Werror=implicit-function-declaration)
objs=()
for s in start.S rt.c xcoff.c kernel.c fs.c proc.c ext.c sock.c main.c; do
  o="$out/${s%.*}.o"
  clang "${cflags[@]}" -c "$here/$s" -o "$o"
  objs+=("$o")
done
"$ld" -static -e _start -Ttext-segment=0x40000000000 "${objs[@]}" -o "$out/aixemu-loader"
echo "$out/aixemu-loader"
