#!/usr/bin/env bash
# Wait until REGEX appears in console output written after the call started,
# optionally then type TEXT.   vm/expect.sh REGEX [TEXT] [TIMEOUT_SECONDS]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
log="$root/private/vm/console.log"
rx=$1; text=${2:-}; timeout=${3:-1800}
start=$(stat -c %s "$log")
deadline=$((SECONDS + timeout))
until tail -c +$((start + 1)) "$log" | grep -aqE -- "$rx"; do
  (( SECONDS < deadline )) || { echo "timeout waiting for: $rx" >&2; exit 1; }
  sleep 2
done
[[ -n "$text" ]] && "$root/vm/send.sh" "$text"
exit 0
