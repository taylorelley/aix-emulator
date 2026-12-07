#!/usr/bin/env bash
# GNU hello 2.12.3 (autoconf + gnulib): cross-configure for AIX with aixkit,
# build, run on AIX (greeting, --version, --help, a gnulib-heavy option).
source "$(dirname "$0")/common.sh"
fetch https://ftp.gnu.org/gnu/hello/hello-2.12.3.tar.gz 0d5f60154382fee10b114a1c34e785d8b1f492073ae2d3a6f7b147687b366aa0
cd "$PORT_SRC"
./configure --host=powerpc64-ibm-aix --disable-nls > configure.log 2>&1 || { tail -30 config.log; exit 1; }
make -j"$(nproc)" > make.log 2>&1 || { grep -E 'error:|undefined reference|\*\*\*' make.log | head -20; exit 1; }
remote hello './hello && ./hello -g "Hello from AIX" && ./hello --version | head -1 && ./hello -t && echo PASS hello' hello
