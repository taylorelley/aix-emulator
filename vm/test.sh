#!/usr/bin/env bash
# Build tests/runtime with aixkit, copy them to the running AIX VM over SSH, run
# them there and print the results. Exit status = number of failed tests.
#   vm/test.sh
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
vm="$root/private/vm"
ssh_opts=(-i "$vm/id_ed25519" -o UserKnownHostsFile="$vm/known_hosts" -o StrictHostKeyChecking=accept-new
          -o ConnectTimeout=20 -o LogLevel=ERROR)

"$root/tests/runtime/build.sh" > /dev/null
scp -q -P 2222 "${ssh_opts[@]}" -r "$root/build/runtime" root@127.0.0.1:/tmp/aixkit-runtime 2>/dev/null \
  || { ssh -p 2222 "${ssh_opts[@]}" root@127.0.0.1 'rm -rf /tmp/aixkit-runtime' 2>/dev/null;
       scp -q -P 2222 "${ssh_opts[@]}" -r "$root/build/runtime" root@127.0.0.1:/tmp/aixkit-runtime; }
ssh -p 2222 "${ssh_opts[@]}" root@127.0.0.1 'sh /tmp/aixkit-runtime/run-on-aix.sh' 2> >(grep -v -e 'db4 error' -e 'Packages' >&2)
