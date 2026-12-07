#!/usr/bin/env bash
# Copy files to the AIX VM and run a command there (in that directory).
#   vm/remote.sh NAME 'command' FILE...     -> /tmp/aixkit/NAME on the VM
#   vm/remote.sh NAME 'command'             (reuse files copied earlier)
# Exit status is the remote command's. Login-script rpm noise is filtered.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
vm="$root/private/vm"
name=$1; cmd=$2; shift 2
opts=(-i "$vm/id_ed25519" -o UserKnownHostsFile="$vm/known_hosts" -o StrictHostKeyChecking=accept-new
      -o ConnectTimeout=20 -o LogLevel=ERROR)
dir="/tmp/aixkit/$name"
if (( $# )); then
  ssh -p 2222 "${opts[@]}" root@127.0.0.1 "rm -rf $dir && mkdir -p $dir" 2>/dev/null
  scp -q -P 2222 "${opts[@]}" -r "$@" "root@127.0.0.1:$dir/"
fi
ssh -p 2222 "${opts[@]}" root@127.0.0.1 "cd $dir && $cmd" 2> >(grep -v -e 'db4 error' -e 'Packages' >&2)
