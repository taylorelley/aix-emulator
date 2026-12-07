#!/usr/bin/env bash
# Start the AIX VM in the background with its console logger attached.
#   vm/start.sh install|maint|disk
# Console log: private/vm/console.log; type into it with vm/send.sh.
# Stop with: vm/send.sh --mon quit
set -euo pipefail
mode=${1:?usage: vm/start.sh install|maint|disk}
root=$(cd "$(dirname "$0")/.." && pwd)
vm="$root/private/vm"
mkdir -p "$vm"

if pgrep -x qemu-system-ppc >/dev/null; then   # process name, truncated to 15 chars
  echo "VM already running" >&2; exit 1
fi
echo "=== vm/start.sh $mode $(date) ===" >> "$vm/console.log"
setsid nohup "$root/vm/run.sh" "$mode" > "$vm/qemu.log" 2>&1 < /dev/null &
for _ in $(seq 50); do [[ -S "$vm/console.sock" ]] && break; sleep 0.2; done
setsid nohup python3 -I "$root/vm/console.py" "$vm/console.sock" \
  --log "$vm/console.log" --fifo "$vm/console.fifo" > "$vm/console-driver.log" 2>&1 < /dev/null &
echo "VM started ($mode); console log: $vm/console.log"
