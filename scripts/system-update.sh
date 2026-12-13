#!/usr/bin/env bash
# rei system update (Void Linux): run xbps-install -Su, then refresh the updates count.
set -u
here="$(cd "$(dirname "$0")" && pwd)"

if command -v xbps-install >/dev/null 2>&1; then
    sudo xbps-install -Su
else
    echo "xbps-install not found (this build targets Void Linux)."
fi

echo; echo 'Checking what is left...'
REI_UPDATES_WAIT=1 "$here/updates.sh"
left=$(sed -n 's/.*"xbps": *\([0-9]*\).*/\1/p' "${XDG_CACHE_HOME:-$HOME/.cache}/rei/updates.json" 2>/dev/null)
if [ -n "$left" ] && [ "$left" -eq 0 ]; then echo 'Up to date.'; elif [ -n "$left" ]; then echo "$left still pending."; fi
echo; read -n 1 -s -r -p 'Done. Press any key to close.'
