#!/bin/sh
# Starts the apps of Tools > Autostart, one after another, when the session starts.
#
#   autostart.sh            start every enabled app of ~/.local/share/rei/autostart.tsv, in order
#   autostart.sh --list     print what would start (enabled, workspace, name, command), starts nothing
#
# Each app is started in turn, a moment (1.5 s) after the previous one, so the windows do not all
# open on top of each other. The workspace column only reaches --list: a window opens where the
# compositor puts it (launching into MangoWC's named scratchpad would need the app_id and title of
# a window that does not exist yet, so nothing is launched hidden here).
# The shell runs this once per login (a marker in XDG_RUNTIME_DIR), not each time it restarts.
# The log is ~/.local/state/rei/autostart.log.
set -u

DATA="${XDG_DATA_HOME:-$HOME/.local/share}/rei"
STATE="${XDG_STATE_HOME:-$HOME/.local/state}/rei"
TABLE="$DATA/autostart.tsv"
LOG="$STATE/autostart.log"
MAX_WS=20  # two monitors, ten workspaces each
TAB="$(printf '\t')"

log() {
    mkdir -p "${LOG%/*}" 2>/dev/null || true
    printf '%s %s\n' "$(date +%H:%M:%S)" "$*" >>"$LOG" 2>/dev/null || true
}

# enabled apps as "1<TAB>workspace<TAB>name<TAB>command"
list() {
    [ -r "$TABLE" ] || return 0
    while IFS="$TAB" read -r on ws name _ cmd || [ -n "${on:-}" ]; do
        case $on in '' | '#'*) continue ;; esac
        [ -n "${cmd:-}" ] || continue
        [ "$on" = 0 ] && continue
        case $ws in '' | *[!0-9]*) ws=0 ;; esac
        [ "$ws" -gt "$MAX_WS" ] && ws=$MAX_WS
        printf '1\t%s\t%s\t%s\n' "$ws" "$name" "$cmd"
    done <"$TABLE"
}

start() {
    if command -v setsid >/dev/null 2>&1; then
        setsid sh -c "$2" </dev/null >/dev/null 2>&1 &
    else
        sh -c "$2" </dev/null >/dev/null 2>&1 &
    fi
    log "$1: started"
    sleep 1.5
}

if [ "${1:-}" = --list ]; then
    list
    exit 0
fi

log "starting $(list | wc -l | tr -d ' ') app(s)"
list | while IFS="$TAB" read -r _ ws name cmd; do
    start "$name" "$cmd"
done
log done
exit 0
