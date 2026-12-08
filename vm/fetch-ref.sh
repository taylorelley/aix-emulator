#!/usr/bin/env bash
# Copy complete AIX libraries from the running VM into private/vm-ref (the
# media's update images only carry changed members). Private, never committed.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
vm="$root/private/vm"; ref="$root/private/vm-ref"; mkdir -p "$ref"
opts=(-i "$vm/id_ed25519" -o UserKnownHostsFile="$vm/known_hosts" -o LogLevel=ERROR)
for l in libc.a libbsd.a libiconv.a libpthreads.a libcrypt.a; do
  scp -q -P 2222 "${opts[@]}" "root@127.0.0.1:/usr/lib/$l" "$ref/$l"
done
ls -l "$ref"
