#!/usr/bin/env bash
# end4pC system update (Void Linux): run xbps-install -Su, optionally Flatpak, then refresh the updates count.
set -u
want_flatpak=${2:-${1:-0}}
here="$(cd "$(dirname "$0")" && pwd)"

if command -v xbps-install >/dev/null 2>&1; then
    sudo xbps-install -Su
else
    echo "xbps-install not found (this build targets Void Linux)."
fi
if [ "$want_flatpak" = 1 ] && command -v flatpak >/dev/null 2>&1; then
    echo; echo '== Flatpak =='; flatpak update
fi

echo; echo 'Checking what is left...'
END4PC_UPDATES_WAIT=1 "$here/updates.sh" 0 "$want_flatpak"
left=$(sed -n 's/.*"pacman": *\([0-9]*\).*"aur": *\([0-9]*\).*"flatpak": *\([0-9]*\).*/\1 \2 \3/p' "${XDG_CACHE_HOME:-$HOME/.cache}/end4pC/updates.json" 2>/dev/null)
total=0; for n in $left; do total=$((total + n)); done
if [ -n "$left" ] && [ "$total" -eq 0 ]; then echo 'Up to date.'; elif [ -n "$left" ]; then echo "$total still pending."; fi
echo; read -n 1 -s -r -p 'Done. Press any key to close.'
