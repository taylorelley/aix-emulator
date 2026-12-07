# Shared helpers for tests/ports/*.sh (source this file).
#   fetch URL SHA256        -> extracted source dir in $PORT_SRC (fresh copy)
# Sets PATH to the aixkit toolchain and exports CC/AR/RANLIB/NM/CHOST.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
PORTS="$ROOT/build/ports"
export PATH="$ROOT/build/aixkit/bin:$PATH"
export CC=aix-cc CXX=aix-c++ AR=aix-ar RANLIB=aix-ranlib NM=aix-nm STRIP=aix-strip CHOST=powerpc64-ibm-aix
mkdir -p "$PORTS/dl"

fetch() {
  local url=$1 sha=$2 f
  f="$PORTS/dl/$(basename "$url")"
  [[ -s "$f" ]] || curl -sSfL -o "$f" "$url"
  echo "$sha  $f" | sha256sum -c --quiet
  PORT_SRC="$PORTS/$(basename "$url" | sed -E 's/\.tar\.(gz|xz|bz2)$//')"
  rm -rf "$PORT_SRC"
  tar xf "$f" -C "$PORTS"
}

# remote NAME 'command' FILE...   run on the AIX VM (see vm/remote.sh)
remote() { "$ROOT/vm/remote.sh" "$@"; }
