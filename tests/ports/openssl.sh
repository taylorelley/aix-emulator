#!/usr/bin/env bash
# OpenSSL 3.5.10 (LTS): cross-configure (aix64-gcc target, portable C, static)
# with aixkit; on AIX run version, digests vs known vectors, an AES-256-CBC
# round trip, RSA key generation/sign/verify, and a short speed test.
source "$(dirname "$0")/common.sh"
fetch https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz 809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
cd "$PORT_SRC"
./Configure aix64-gcc no-asm no-shared no-tests no-docs CC=aix-cc AR=aix-ar RANLIB=aix-ranlib > configure.log 2>&1 || { tail -20 configure.log; exit 1; }
make -j"$(nproc)" build_programs > make.log 2>&1 || { grep -E 'error:|undefined reference|\*\*\*' make.log | head -20; exit 1; }
remote openssl '
  ./openssl version;
  [ "$(printf abc | ./openssl dgst -sha256 -r | cut -c1-16)" = ba7816bf8f01cfea ] && echo "PASS sha256 vector";
  [ "$(printf abc | ./openssl dgst -sha512 -r | cut -c1-16)" = ddaf35a193617aba ] && echo "PASS sha512 vector";
  head -c 1048576 /dev/urandom > in.bin;
  ./openssl enc -aes-256-cbc -pbkdf2 -k secret -in in.bin -out in.enc && ./openssl enc -d -aes-256-cbc -pbkdf2 -k secret -in in.enc -out in.dec && cmp in.bin in.dec && echo "PASS aes-256-cbc round trip";
  ./openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out key.pem 2>/dev/null && ./openssl pkey -in key.pem -pubout -out pub.pem &&
  ./openssl dgst -sha256 -sign key.pem -out sig.bin in.bin && ./openssl dgst -sha256 -verify pub.pem -signature sig.bin in.bin && echo "PASS rsa-2048 sign/verify";
  ./openssl speed -seconds 1 sha256 2>/dev/null | tail -1' apps/openssl
