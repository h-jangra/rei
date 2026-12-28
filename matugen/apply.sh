#!/usr/bin/env bash
# Usage: apply.sh WALLPAPER [MODE TYPE ACCENT THEME PRIMARY SECONDARY TERTIARY [PALETTE_IMAGE [record|palette-only]]]
# The shell can supply an independent palette image and manage the running desktop itself.
# A theme (a name in schemes/ or ~/.local/share/rei/themes/) replaces the generated palette: the wallpaper only decides the picture.
# Writes the wallpaper path and regenerates the palette; the running shell picks it up via inotify.
# With an accent colour the palette is built from that colour instead of the wallpaper.
# The palette is generated to a temporary file, checked, and only then moved into place, so a failure keeps the palette that is
# already applied (and the theme it came from) and is reported instead of leaving a stale one silently.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
state="${XDG_STATE_HOME:-$HOME/.local/state}/rei"
generated="$state/generated"
mkdir -p "$generated"

logfile="$state/matugen.log"
if [ -f "$logfile" ] && [ "$(stat -c %s "$logfile" 2>/dev/null || echo 0)" -gt 1048576 ]; then
    mv -f "$logfile" "$logfile.old" || true
fi
log() { printf '%s %s\n' "$(date '+%F %T')" "$*" >>"$logfile" 2>/dev/null || true; }
notify() {
    if command -v notify-send >/dev/null 2>&1; then notify-send -a rei "$1" "$2" >/dev/null 2>&1 || true; fi
}
fail() { log "error: $*"; notify "Colors not changed" "$*"; exit 1; }

[ "$#" -ge 1 ] && [ -n "$1" ] || fail "no wallpaper given"
wall="$(realpath -e -- "$1" 2>/dev/null)" || fail "wallpaper not found: $1"
[ -f "$wall" ] && [ -r "$wall" ] || fail "wallpaper is not a readable file: $wall"
mode="${2:-dark}"
type="${3:-scheme-neutral}"
accent="${4:-}"
theme="${5:-}"
picks=("${6:-}" "${7:-}" "${8:-}")  # accent names inside the theme
src="${9:-$wall}"
source_image="$(realpath -e -- "$src" 2>/dev/null)" || fail "palette image not found: $src"
[ -f "$source_image" ] && [ -r "$source_image" ] || fail "palette image is not a readable file: $source_image"
action="${10:-external}"

case "$mode" in dark|light|smart) ;; *) fail "unknown color mode: $mode" ;; esac
log "run wall=$wall source=$source_image mode=$mode scheme=$type accent=${accent:-none} theme=${theme:-none} action=$action matugen=$(matugen --version 2>/dev/null || echo missing)"

# One palette at a time. A request that a newer one replaced while it waited does not publish its palette.
token="$$-$(date +%s%N)"
request="$generated/palette.request"
printf '%s\n' "$token" >"$request.$$" && mv -f "$request.$$" "$request"
locked=0
if command -v flock >/dev/null 2>&1; then
    exec 9>"$state/palette.lock"
    flock 9
    locked=1
fi

tmp="$generated/.colors.json.$$"
status_tmp="$generated/.palette.json.$$"
cleanup() { rm -f "$tmp" "$status_tmp"; }
trap cleanup EXIT

# The matugen config is generated here so the templates it reads are found next to this script
# wherever the shell is installed (no path of the source folder is baked in).
cfg="$generated/matugen.toml"
toml_escape() { local s=$1; s=${s//\\/\\\\}; s=${s//\"/\\\"}; printf '%s' "$s"; }
printf '[config]\nversion_check = false\n\n[templates.colors]\ninput_path = "%s"\noutput_path = "%s"\n' \
    "$(toml_escape "$here/colors.json.tpl")" "$(toml_escape "$tmp")" >"$cfg"

err=""
if [[ "$theme" =~ ^[A-Za-z0-9_-]+$ ]]; then
    log "theme=$theme mode=$mode picks=${picks[*]}"
    if ! err="$(REI_COLORS_OUT="$tmp" python3 -I "$here/named_scheme.py" --apply "$theme" "$mode" "${picks[@]}" 2>&1)"; then
        fail "theme '$theme' could not be applied: ${err:-unknown error}"
    fi
elif [[ "$accent" =~ ^#[0-9a-fA-F]{6}$ ]]; then
    # Neutral is nearly grey by design, so an accent would barely show: it gets Tonal Spot instead (Monochrome stays grey).
    [ "$type" = scheme-neutral ] && type=scheme-tonal-spot
    log "accent=$accent mode=$mode scheme=$type"
    if ! err="$(matugen color hex "$accent" --mode "$mode" --type "$type" -c "$cfg" 2>&1 >/dev/null)"; then
        fail "matugen (accent $accent) failed: ${err:-no error message}"
    fi
else
    log "image=$source_image mode=$mode scheme=$type"
    if ! err="$(matugen --source-color-index 0 image "$source_image" --mode "$mode" --type "$type" -c "$cfg" 2>&1 >/dev/null)"; then
        fail "matugen failed for $source_image: ${err:-no error message}"
    fi
fi

# A palette the shell cannot use must never replace a good one: every role it reads has to be a hex colour.
python3 - "$tmp" <<'PY' || fail "the generated palette is not valid (see above)"
import json, re, sys
path = sys.argv[1]
try:
    data = json.load(open(path))
except (OSError, ValueError) as e:
    print(f"palette: cannot read {path}: {e}", file=sys.stderr)
    sys.exit(1)
need = ("background", "surface", "on_surface", "surface_container", "surface_container_high",
        "primary", "on_primary", "secondary", "tertiary", "outline", "error")
bad = [k for k in need if not (isinstance(data.get(k), str) and re.fullmatch(r"#[0-9a-fA-F]{6}", data[k]))]
if bad:
    print("palette: missing or invalid roles: " + ", ".join(bad), file=sys.stderr)
    sys.exit(1)
wrong = [k for k, v in data.items() if not (isinstance(v, str) and re.fullmatch(r"#[0-9a-fA-F]{6}", v))]
if wrong:
    print("palette: invalid colors: " + ", ".join(wrong[:10]), file=sys.stderr)
    sys.exit(1)
PY

[ "$(cat "$request" 2>/dev/null || true)" = "$token" ] || { log "superseded by a newer palette request"; exit 0; }

# What the applied palette was made from, for the shell (it re-reads this when colors.json changes).
python3 - "$source_image" "$wall" "$theme" "$accent" "$mode" "$type" >"$status_tmp" <<'PY'
import json, sys, time
keys = ("source", "wallpaper", "theme", "accent", "mode", "scheme")
data = dict(zip(keys, sys.argv[1:7]))
data["time"] = int(time.time())
print(json.dumps(data))
PY
mv -f "$status_tmp" "$generated/palette.json"
mv -f "$tmp" "$generated/colors.json"

if [[ "$action" != palette-only ]]; then
    printf '%s\n' "$wall" >"$state/.wallpaper.txt.$$" && mv -f "$state/.wallpaper.txt.$$" "$state/wallpaper.txt"
fi
[ "$locked" = 0 ] || exec 9>&-
log "ok source=$source_image theme=${theme:-none} accent=${accent:-none} mode=$mode scheme=$type"

# keep nvim colorscheme in step with the named theme
case "$theme" in
    tokyonight|catppuccin|everforest|nord|rosepine|onedark|dracula)
        nvim_init="${XDG_CONFIG_HOME:-$HOME/.config}/nvim/init.lua"
        if [ -f "$nvim_init" ] && grep -q 'vim.cmd.colorscheme(' "$nvim_init"; then
            sed -i "s/vim\\.cmd\\.colorscheme([\"'][^\"']*[\"'])/vim.cmd.colorscheme(\"$theme\")/" "$nvim_init"
        fi
        ;;
esac

if [[ "$action" == external ]]; then
    bin="$(command -v rei || true)"
    if [ -z "$bin" ] && [ -x "$here/../build/rei" ]; then bin="$here/../build/rei"; fi
    [ -z "$bin" ] || "$bin" wallpaper "$wall" >/dev/null 2>&1 || true
fi
# The palette written for the other programs (kitty, foot...): only the templates switched on in Settings -> Appearance -> Templates.
python3 -I "$here/../scripts/templates.py" >/dev/null 2>&1 || true
# The login screen's published look (/var/lib/rei-greet/look): a no-op when the greeter is not installed.
if command -v rei-greet >/dev/null 2>&1; then rei-greet --sync >/dev/null 2>&1 || true; fi
# The user's own matugen templates (~/.config/matugen/config.toml, for the apps the shell has no template for): the same wallpaper,
# mode and type. With an accent, or a named theme (which matugen cannot read), they get a palette built from that colour instead.
user_cfg="${XDG_CONFIG_HOME:-$HOME/.config}/matugen/config.toml"
if [ -f "$user_cfg" ] && command -v matugen >/dev/null 2>&1; then
    src=""
    if [[ "$accent" =~ ^#[0-9a-fA-F]{6}$ ]]; then src="$accent"
    elif [[ "$theme" =~ ^[A-Za-z0-9_-]+$ ]]; then
        src="$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1])).get("primary",""))' "$generated/colors.json" 2>/dev/null || true)"
    fi
    if [[ "$src" =~ ^#[0-9a-fA-F]{6}$ ]]; then
        [ "$type" = scheme-neutral ] && type=scheme-tonal-spot
        matugen color hex "$src" --mode "$mode" --type "$type" -c "$user_cfg" >/dev/null 2>&1 || true
    else
        matugen --source-color-index 0 image "$source_image" --mode "$mode" --type "$type" -c "$user_cfg" >/dev/null 2>&1 || true
    fi
fi
