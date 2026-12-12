#!/bin/bash
# Restarts the rei shell. Used by the control center's restart button, by `rei "restart"` and by SUPER + R.
# It works from outside the shell on purpose: it also fixes a shell that no longer answers.
root="$(cd "$(dirname "$0")/.." && pwd)"
exe="$root/build/rei"
marker="${XDG_RUNTIME_DIR:-/tmp}/rei-wants-restart"
watched=0
pgrep -f "$root/scripts/watchdog.sh" >/dev/null && watched=1
[ "$watched" = 1 ] && touch "$marker"  # the watchdog restarts the shell itself when it sees this
pkill -x rei                                   # SIGTERM: the shell closes cleanly
for _ in $(seq 40); do pgrep -x rei >/dev/null || break; sleep 0.1; done
if pgrep -x rei >/dev/null; then pkill -9 -x rei; sleep 0.3; fi   # it did not close in 4 s: force it
[ "$watched" = 0 ] && setsid "$exe" >/dev/null 2>&1 &
exit 0
