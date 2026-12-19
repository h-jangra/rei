#!/bin/sh
# Runs the shell in the foreground (as the compositor autostart) and brings it back after a crash:
# a dead shell also means no bar, no notifications and no polkit agent until it returns.
# `rei quit` still stops it for good (clean exit, no marker); scripts/restart.sh touches the
# marker below before killing, so a requested restart comes back under the watchdog too.
exe="$(command -v rei || true)"
if [ -z "$exe" ]; then
    root="$(cd "$(dirname "$0")/.." && pwd)"
    exe="$root/build/rei"
fi
[ -x "$exe" ] || { echo "rei: no rei binary found (install the shell first)" >&2; exit 1; }
marker="${XDG_RUNTIME_DIR:-/tmp}/rei-wants-restart"
crashes=0
burst_start=0
while true; do
    rm -f "$marker"  # a restart requested while the shell was down is satisfied by starting it now
    "$exe" </dev/null >/dev/null   # the session's stdout may be the VT: the shell starts in the foreground, not its usage text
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
        echo "rei: crashed $crashes times in a minute, giving up (fix the build, then start it again)" >&2
        exit 1
    fi
    echo "rei: exited with $rc, restarting in 2 s ($crashes/5)" >&2
    sleep 2
done
