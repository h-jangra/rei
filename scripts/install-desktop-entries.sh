#!/bin/sh
# Installs desktop entries for built/installed rei apps.
# Uses the installed command name (no build/ symlink dependency).
set -e
dir=$(cd "$(dirname "$0")/.." && pwd)
target="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$target"
for template in "$dir"/assets/rei-*.desktop; do
    name=$(basename "$template" .desktop)          # rei-player
    if [ -x "$dir/build/$name" ] || command -v "$name" >/dev/null 2>&1; then
        grep -v '^# @DIR@' "$template" | sed "s|@DIR@|$dir|g" > "$target/$name.desktop"
        echo "in the application menu: $target/$name.desktop"
    fi
done
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$target" 2>/dev/null || true
