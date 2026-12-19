#!/bin/sh
# Installs desktop entries for built/installed rei apps.
# @DIR@ in the templates is the folder the icons are read from: the installed runtime files
# when they exist, else this checkout.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
runtime="${XDG_DATA_HOME:-$HOME/.local/share}/rei/runtime"
dir=$here
[ -f "$runtime/assets/icon-map.txt" ] && dir=$runtime
target="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$target"
for template in "$here"/assets/rei-*.desktop; do
    name=$(basename "$template" .desktop)          # rei-player
    if [ -x "$here/build/$name" ] || command -v "$name" >/dev/null 2>&1; then
        grep -v '^# @DIR@' "$template" | sed "s|@DIR@|$dir|g" > "$target/$name.desktop"
        echo "in the application menu: $target/$name.desktop"
    fi
done
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$target" 2>/dev/null || true
