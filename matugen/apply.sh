#!/usr/bin/env bash
# Usage: apply.sh WALLPAPER [MODE TYPE ACCENT THEME PRIMARY SECONDARY TERTIARY [PALETTE_IMAGE [record|palette-only]]]
# The shell can supply an independent palette image and manage the running desktop itself.
# A theme (a name in schemes/ or ~/.local/share/end4pC/themes/) replaces the generated palette: the wallpaper only decides the picture.
# Writes the wallpaper path and regenerates the palette; the running shell picks it up via inotify.
# With an accent colour the palette is built from that colour instead of the wallpaper.
set -euo pipefail
wall="$(realpath "$1")"
mode="${2:-dark}"
type="${3:-scheme-neutral}"
accent="${4:-}"
theme="${5:-}"
picks=("${6:-}" "${7:-}" "${8:-}")  # accent names inside the theme
source_image="$(realpath "${9:-$wall}")"
action="${10:-external}"
state="${XDG_STATE_HOME:-$HOME/.local/state}/end4pC"
mkdir -p "$state/generated"
cfg="$HOME/.config/end4pC/matugen/config.toml"
if [[ "$theme" =~ ^[A-Za-z0-9_-]+$ ]] && python3 -I "$HOME/.config/end4pC/matugen/named_scheme.py" --apply "$theme" "$mode" "${picks[@]}"; then
    :  # the theme's own colours are in place
elif [[ "$accent" =~ ^#[0-9a-fA-F]{6}$ ]]; then
    # Neutral is nearly grey by design, so an accent would barely show: it gets Tonal Spot instead (Monochrome stays grey).
    [ "$type" = scheme-neutral ] && type=scheme-tonal-spot
    matugen color hex "$accent" --mode "$mode" --type "$type" -c "$cfg" >/dev/null
else
    matugen --source-color-index 0 image "$source_image" --mode "$mode" --type "$type" -c "$cfg" >/dev/null
fi
if [[ "$action" != palette-only ]]; then
    printf '%s\n' "$wall" > "$state/wallpaper.txt"
fi
if [[ "$action" == external ]]; then
    bin="$(command -v end4pC || true)"
    [ -n "$bin" ] || bin="$HOME/.config/end4pC/build/end4pC"
    "$bin" wallpaper "$wall" >/dev/null 2>&1 || true
fi
# The palette written for the other programs (kitty, foot...): only the templates switched on in Settings -> Appearance -> Templates.
python3 -I "$HOME/.config/end4pC/scripts/templates.py" >/dev/null 2>&1 || true
# The login screen's published look (/var/lib/end4pC-greet/look): a no-op when the greeter is not installed.
if [ -x "$HOME/.config/end4pC/build/end4pC-greet" ]; then "$HOME/.config/end4pC/build/end4pC-greet" --sync >/dev/null 2>&1 || true; elif command -v end4pC-greet >/dev/null 2>&1; then end4pC-greet --sync >/dev/null 2>&1 || true; fi
# The user's own matugen templates (~/.config/matugen/config.toml, for the apps the shell has no template for): the same wallpaper,
# mode and type. With an accent, or a named theme (which matugen cannot read), they get a palette built from that colour instead.
user_cfg="${XDG_CONFIG_HOME:-$HOME/.config}/matugen/config.toml"
if [ -f "$user_cfg" ] && command -v matugen >/dev/null 2>&1; then
    src=""
    if [[ "$accent" =~ ^#[0-9a-fA-F]{6}$ ]]; then src="$accent"
    elif [[ "$theme" =~ ^[A-Za-z0-9_-]+$ ]]; then
        src="$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1])).get("primary",""))' "$state/generated/colors.json" 2>/dev/null || true)"
    fi
    if [[ "$src" =~ ^#[0-9a-fA-F]{6}$ ]]; then
        [ "$type" = scheme-neutral ] && type=scheme-tonal-spot
        matugen color hex "$src" --mode "$mode" --type "$type" -c "$user_cfg" >/dev/null 2>&1 || true
    else
        matugen --source-color-index 0 image "$source_image" --mode "$mode" --type "$type" -c "$user_cfg" >/dev/null 2>&1 || true
    fi
fi
