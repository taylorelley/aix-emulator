#!/usr/bin/env bash
# Type into the AIX VM console held by vm/console.py.
#   vm/send.sh '1\r'          (escapes \r \n \t are interpreted by console.py)
#   vm/send.sh --mon 'change cd0 /path/disc2.iso'   send a QEMU monitor command
set -euo pipefail
vm=$(cd "$(dirname "$0")/.." && pwd)/private/vm
if [[ ${1:-} == --mon ]]; then
  python3 -I -c '
import socket, sys, time
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.settimeout(2)
time.sleep(0.3); s.recv(65536)
s.sendall((sys.argv[2] + "\n").encode()); time.sleep(0.5)
print(s.recv(65536).decode(errors="replace"))' "$vm/monitor.sock" "$2"
else
  printf 'send %s\n' "$1" > "$vm/console.fifo"
fi
