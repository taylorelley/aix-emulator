#!/bin/sh
# runkb.sh -- kblock-call VM sweep runner (naive convention: r2 = the
# descriptor's TOC word; no blockr2 override).
#
# Reconstructed from the sweep procedure recorded in the kblock-call
# report (section 2, "Runners"): entries {0..9, 11..14} (index 10 is
# terminate-modules -- contract known, never called) x shapes
# {0, 5, 6, 1, 2, 4, 3}, ordered read-only first, mutating next,
# setup-based, destructive last -- plus verify0 (entry 0, shape 7).
# Each (entry, shape) pair is a FRESH process invocation with a 15s
# wall-clock watchdog (the probe's own 10s self-alarm normally fires
# first); per-pair output is captured under logs/ and a VERDICT summary
# is printed at the end.
#
# runkb-block.sh runs the same sweep with the r2=block override
# (argv[3] = "blockr2").
#
# Usage (from the repo root; the probe binary and libgreet.a must land
# in the same directory as this script, as vm/remote.sh arranges):
#   build/aixkit/bin/aix-cc -O1 -Wall tests/aixemu/progs/kblock-call.c \
#       -o /tmp/kblock-call
#   vm/remote.sh kb 'sh runkb.sh' /tmp/kblock-call \
#       tests/aixemu/progs/runkb.sh build/runtime/libgreet.a

PROB=${PROB:-./kblock-call}
LOGDIR=logs

rm -rf "$LOGDIR"
mkdir -p "$LOGDIR"
: >"$LOGDIR/summary.txt"

# run_pair ENTRY SHAPE [OVERRIDE]
run_pair() {
	e=$1
	s=$2
	ov=$3
	tag="e${e}s${s}${ov:+-blockr2}"
	log="$LOGDIR/$tag.log"
	if [ -n "$ov" ]; then
		"$PROB" "$e" "$s" "$ov" >"$log" 2>&1 &
	else
		"$PROB" "$e" "$s" >"$log" 2>&1 &
	fi
	pid=$!
	# 15s wall-clock watchdog: kill the child if it is somehow still
	# running after 15s. (A poll loop on kill -0 cannot work: it
	# succeeds on an unreaped zombie, so the loop would never see the
	# child exit. wait reaps the child, then the watchdog is killed.)
	(
		sleep 15
		kill -9 "$pid" 2>/dev/null
	) >/dev/null 2>&1 &   # the orphaned sleep must not hold the ssh stdout
	wdog=$!
	wait "$pid"
	rc=$?
	kill "$wdog" 2>/dev/null
	wait "$wdog" 2>/dev/null
	if [ "$rc" -gt 128 ]; then
		if [ "$rc" -eq 137 ]; then
			printf 'runner: child killed by the 15s watchdog\n' \
			    >>"$log"
		else
			printf 'runner: child died by signal %d\n' \
			    "$((rc - 128))" >>"$log"
		fi
	fi
	v=$(grep '^VERDICT' "$log" 2>/dev/null)
	[ -n "$v" ] || v="NO-VERDICT (rc=$rc)"
	printf '%-18s rc=%-4d %s\n' "$tag" "$rc" "$v" \
	    >>"$LOGDIR/summary.txt"
}

for e in 0 1 2 3 4 5 6 7 8 9 11 12 13 14; do
	for s in 0 5 6 1 2 4 3; do
		run_pair "$e" "$s"
	done
done
run_pair 0 7 # verify0: re-verify the documented +0=load contract

echo "== VERDICT summary (logs/summary.txt) =="
cat "$LOGDIR/summary.txt"