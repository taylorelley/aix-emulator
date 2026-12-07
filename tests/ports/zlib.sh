#!/usr/bin/env bash
# zlib 1.4: cross-build with aixkit, then run its example/minigzip checks on AIX.
source "$(dirname "$0")/common.sh"
fetch https://zlib.net/zlib-1.4.tar.gz 02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584
cd "$PORT_SRC"
./configure --static > configure.log
make -j"$(nproc)" > make.log
remote zlib './example && echo "PASS zlib example";
  echo "hello world" | ./minigzip | ./minigzip -d | grep -q "hello world" && echo "PASS zlib minigzip pipe";
  dd if=/dev/urandom of=r.bin bs=1024 count=2048 2>/dev/null;
  ./minigzip -c r.bin > r.gz && ./minigzip -d -c r.gz > r.out && cmp r.bin r.out && echo "PASS zlib 2MB round trip"' \
  example minigzip
