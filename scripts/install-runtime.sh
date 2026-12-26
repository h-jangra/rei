#!/bin/sh
# Copies the files Rei needs at runtime (assets, scripts, matugen) out of the source tree:
#   install-runtime.sh [SOURCE] [DEST]
# DEST defaults to $XDG_DATA_HOME/rei/runtime. The user's settings (config.json, themes,
# autostart.tsv, notes...) live one level up in $XDG_DATA_HOME/rei and are never touched.
# The binaries find this folder themselves ($XDG_DATA_HOME/rei/runtime), so the source
# checkout can be moved or deleted afterwards; source-dir here is only for `rei update`.
set -eu
root=${1:-$(cd "$(dirname "$0")/.." && pwd)}
dest=${2:-${XDG_DATA_HOME:-$HOME/.local/share}/rei/runtime}

case "$dest" in
    ""|/|"$HOME"|"$HOME/"|*/..|../*|..)
        echo "install-runtime: refusing unsafe destination: $dest" >&2
        exit 1
        ;;
esac

install_file() { # mode, path relative to the source tree
    mkdir -p "$dest/$(dirname "$2")"
    install -m"$1" "$root/$2" "$dest/$2"
}

rm -rf -- "$dest/assets" "$dest/scripts" "$dest/matugen" "$dest/schemes"
mkdir -p -- "$dest"
cp -a "$root/assets" "$dest/assets"
cp -a "$root/schemes" "$dest/schemes"  # the built-in themes (named_scheme.py reads them next to matugen/)

# The scripts the shell and its windows call at runtime.
for f in \
    scripts/audio_devices.py \
    scripts/autostart.sh \
    scripts/brightness.sh \
    scripts/cc.sh \
    scripts/file_defaults.py \
    scripts/mangoconf.py \
    scripts/netbt.sh \
    scripts/peripherals.sh \
    scripts/pickaccent.sh \
    scripts/presets.py \
    scripts/privacy_watch.py \
    scripts/restart.sh \
    scripts/screenshot.sh \
    scripts/system_appearance.py \
    scripts/system_session.py \
    scripts/templates.py \
    scripts/translate.sh \
    scripts/update.sh \
    scripts/updates.sh \
    scripts/wallpaper_online.py \
    scripts/watchdog.sh \
    scripts/webapp.sh \
    scripts/wipeclipboard.sh \
    matugen/apply.sh \
    matugen/named_scheme.py \
    matugen/schemes.py; do
    install_file 755 "$f"
done
for f in scripts/cava/raw_output_config.txt matugen/colors.json.tpl; do
    install_file 644 "$f"
done

printf '%s\n' "$root" >"$dest/source-dir"
