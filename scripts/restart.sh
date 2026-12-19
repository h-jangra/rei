#!/bin/bash
# Restarts the rei shell. Used by the control center's restart button, by `rei "restart"` and by SUPER + R.
# It works from outside the shell on purpose: it also fixes a shell that no longer answers.
exe="$(command -v rei || true)"
[ -n "$exe" ] || exe="$(cd "$(dirname "$0")/.." && pwd)/build/rei"
[ -x "$exe" ] || exe=""
[ "$exe" = "" ] && ! pgrep -f "$(dirname "$0")/watchdog.sh" >/dev/null && { echo "rei: no rei binary found to restart it" >&2; exit 1; }
marker="${XDG_RUNTIME_DIR:-/tmp}/rei-wants-restart"
watched=0
pgrep -f "$(dirname "$0")/watchdog.sh" >/dev/null && watched=1
[ "$watched" = 1 ] && touch "$marker"  # the watchdog restarts the shell itself when it sees this
pkill -x rei                                   # SIGTERM: the shell closes cleanly
for _ in $(seq 40); do pgrep -x rei >/dev/null || break; sleep 0.1; done
if pgrep -x rei >/dev/null; then pkill -9 -x rei; sleep 0.3; fi   # it did not close in 4 s: force it
[ "$watched" = 0 ] && [ -n "$exe" ] && setsid "$exe" >/dev/null 2>&1 &
exit 0
