#!/usr/bin/env bash
# end4pC update checker (Void Linux). Counts pending xbps updates and optionally Flatpak.
# Writes ~/.cache/end4pC/updates.json. Only one check runs at a time.
set -u
dir="${XDG_CACHE_HOME:-$HOME/.cache}/end4pC"
mkdir -p "$dir"
exec 9>"$dir/updates.lock"
# END4PC_UPDATES_WAIT=1: wait for a check already running instead of skipping.
if [ "${END4PC_UPDATES_WAIT:-0}" = 1 ]; then flock -w 180 9 || exit 0; else flock -n 9 || exit 0; fi

want_flatpak=${2:-${1:-0}}
xbps=0; flatpak=0
if command -v xbps-install >/dev/null 2>&1; then
    xbps=$(xbps-install -Sun 2>/dev/null | grep -c . || true)
fi
if [ "$want_flatpak" = 1 ] && command -v flatpak >/dev/null 2>&1; then
    flatpak=$(flatpak remote-ls --updates --columns=application 2>/dev/null | wc -l)
fi
printf '{"pacman": %d, "aur": 0, "flatpak": %d, "time": %d}\n' "$xbps" "$flatpak" "$(date +%s)" > "$dir/updates.json.tmp"
mv -f "$dir/updates.json.tmp" "$dir/updates.json"
