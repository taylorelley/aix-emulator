#!/usr/bin/env bash
# Build the aixemu loaders into build/aixemu/ (freestanding, static):
#   aixemu-loader    Linux ppc64 big-endian ELFv1 -- runs 64-bit (0x01F7)
#                    guests, under qemu-ppc64.
#   aixemu32-loader  Linux ppc32 big-endian System V -- runs 32-bit (0x01DF)
#                    guests, under qemu-ppc (M5 ruling 1: a 32-bit guest is a
#                    different emulator binary; the 64-bit loader execs this).
# Needs clang and build/toolchain-linux (tools/build-binutils-linux.sh); the
# same powerpc64-linux-gnu-ld links both widths (-m elf32ppclinux for 32-bit).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out="$root/build/aixemu"
ld="$root/build/toolchain-linux/bin/powerpc64-linux-gnu-ld"
[[ -x "$ld" ]] || "$root/tools/build-binutils-linux.sh" >/dev/null
mkdir -p "$out"
srcs=(start.S rt.c xcoff.c kernel.c fs.c proc.c ext.c sock.c main.c)
warn=(-Wall -Wextra -Wno-unused-parameter -Werror=implicit-function-declaration)
base=(-O2 -g -ffreestanding -fno-builtin -fno-stack-protector -fno-pic)

# 64-bit loader (Linux ppc64 ELFv1) -- unchanged.
cflags=(--target=powerpc64-linux-gnu -mabi=elfv1 -mcpu=power8 "${base[@]}" "${warn[@]}")
objs=()
for s in "${srcs[@]}"; do
  o="$out/${s%.*}.o"
  clang "${cflags[@]}" -c "$here/$s" -o "$o"
  objs+=("$o")
done
"$ld" -static -e _start -Ttext-segment=0x40000000000 "${objs[@]}" -o "$out/aixemu-loader"

# 32-bit loader (Linux ppc32 System V). Objects kept separate (o32/) so the
# two widths do not collide. -mcpu=604 mirrors the guest/libc pre-isel Book-A
# baseline (libc/build.sh, kit/share/powerpc-ibm-aix.cfg): clang's default
# powerpc-linux-gnu CPU may emit isel (ISA 2.06+), which qemu-ppc's 32-bit
# CPUs (604/740/750) SIGILL on -- and a loader that SIGILLs takes the whole
# 32-bit stack down with it. 604 is pre-isel and is qemu-ppc's default CPU.
o32="$out/o32"
mkdir -p "$o32"
cflags32=(--target=powerpc-linux-gnu -mcpu=604 "${base[@]}" "${warn[@]}")
objs32=()
for s in "${srcs[@]}"; do
  o="$o32/${s%.*}.o"
  clang "${cflags32[@]}" -c "$here/$s" -o "$o"
  objs32+=("$o")
done
# 64-bit arithmetic builtins: 32-bit PowerPC has no hardware 64-bit divide,
# and rt.c's formatter divides u64 values (vfmt -> __udivdi3). Compiled from
# the same compiler-rt sources (Apache-2.0 WITH LLVM-exception) as the 32-bit
# libc builtins; the full di3 set is linked so any 64-bit arithmetic resolves.
crt=""
for d in "$root"/build/src/compiler-rt-*.src/lib/builtins; do
  [[ -d "$d" ]] && crt="$d"
done
[[ -n "$crt" ]] || { echo "aixemu32: run tools/build-compiler-rt.sh first (64-bit division builtins)" >&2; exit 1; }
for b in udivmoddi4 udivdi3 umoddi3 divdi3 moddi3; do
  clang --target=powerpc-linux-gnu -m32 -mcpu=604 -O2 -fno-builtin -ffreestanding -I"$crt" \
    -w -DCOMPILER_RT_HAS_FLOAT16=0 -c "$crt/$b.c" -o "$o32/builtin_$b.o"
  objs32+=("$o32/builtin_$b.o")
done
"$ld" -m elf32ppclinux -static -z noexecstack -e _start -Ttext-segment=0x100000 \
  "${objs32[@]}" -o "$out/aixemu32-loader"

echo "$out/aixemu32-loader"
echo "$out/aixemu-loader"