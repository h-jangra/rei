#!/bin/bash
# Runs the shell in the foreground (as the compositor autostart) and brings it back after a crash:
# a dead shell also means no bar, no notifications and no polkit agent until it returns.
# `end4pC quit` still stops it for good (clean exit, no marker); scripts/restart.sh touches the
# marker below before killing, so a requested restart comes back under the watchdog too.
exe="$(cd "$(dirname "$0")/.." && pwd)/build/end4pC"
marker="${XDG_RUNTIME_DIR:-/tmp}/end4pC-wants-restart"
crashes=0
burst_start=0
while true; do
    rm -f "$marker"  # a restart requested while the shell was down is satisfied by starting it now
    "$exe"
    rc=$?
    if [ -e "$marker" ]; then
        rm -f "$marker"
        sleep 1
        continue
    fi
    [ "$rc" -eq 0 ] && exit 0
    now="$(date +%s)"
    [ $((now - burst_start)) -gt 60 ] && { crashes=0; burst_start="$now"; }
    crashes=$((crashes + 1))
    if [ "$crashes" -gt 5 ]; then
        echo "end4pC: crashed $crashes times in a minute, giving up (fix the build, then start it again)" >&2
        exit 1
    fi
    echo "end4pC: exited with $rc, restarting in 2 s ($crashes/5)" >&2
    sleep 2
done
