#!/usr/bin/env bash
# rei update checker (Void Linux). Counts pending XBPS updates.
# Writes ~/.cache/rei/updates.json. Only one check runs at a time.
set -u
dir="${XDG_CACHE_HOME:-$HOME/.cache}/rei"
mkdir -p "$dir"
exec 9>"$dir/updates.lock"
# REI_UPDATES_WAIT=1: wait for a check already running instead of skipping.
if [ "${REI_UPDATES_WAIT:-0}" = 1 ]; then flock -w 180 9 || exit 0; else flock -n 9 || exit 0; fi

xbps=0
if command -v xbps-install >/dev/null 2>&1; then
    xbps=$(xbps-install -Sun 2>/dev/null | grep -c . || true)
fi
printf '{"xbps": %d, "time": %d}\n' "$xbps" "$(date +%s)" > "$dir/updates.json.tmp"
mv -f "$dir/updates.json.tmp" "$dir/updates.json"
