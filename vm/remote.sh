#!/usr/bin/env bash
# Copy files to the AIX VM and run a command there (in that directory).
#   vm/remote.sh NAME 'command' FILE...     -> /tmp/aixkit/NAME on the VM
#   vm/remote.sh NAME 'command'             (reuse files copied earlier)
#   vm/remote.sh --fresh NAME 'command' FILE...   (wipe NAME's dir first)
# Exit status is the remote command's. Login-script rpm noise is filtered.
#
# The directory is NOT wiped by default: a previous call's files stay, so a
# second call can add to (or reuse) what the first copied. Wiping on every
# file-copying call used to leave the directory holding only the newest files,
# and a program that had been linked against a library copied by an earlier
# call then silently fell back to the VM's own IBM library -- an invalid
# result that looked like a pass (M5 task 3, concern 5). Pass --fresh when you
# genuinely want a clean directory.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
vm="$root/private/vm"
fresh=0
if [[ ${1-} == --fresh ]]; then
  fresh=1
  shift
fi
name=$1; cmd=$2; shift 2
opts=(-i "$vm/id_ed25519" -o UserKnownHostsFile="$vm/known_hosts" -o StrictHostKeyChecking=accept-new
      -o ConnectTimeout=20 -o LogLevel=ERROR)
dir="/tmp/aixkit/$name"
if (( $# )); then
  if (( fresh )); then
    ssh -p 2222 "${opts[@]}" root@127.0.0.1 "rm -rf $dir" 2>/dev/null
  fi
  ssh -p 2222 "${opts[@]}" root@127.0.0.1 "mkdir -p $dir" 2>/dev/null
  scp -q -P 2222 "${opts[@]}" -r "$@" "root@127.0.0.1:$dir/"
fi
ssh -p 2222 "${opts[@]}" root@127.0.0.1 "cd $dir && $cmd" 2> >(grep -v -e 'db4 error' -e 'Packages' >&2)