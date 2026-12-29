#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT INT TERM

# refuses unsafe destinations
if sh "$ROOT/scripts/install-runtime.sh" "$ROOT" "/" >/dev/null 2>&1; then
  echo "expected / dest to fail" >&2
  exit 1
fi
if sh "$ROOT/scripts/install-runtime.sh" "$ROOT" "$HOME" >/dev/null 2>&1; then
  echo "expected HOME dest to fail" >&2
  exit 1
fi

# installs runtime files into a safe temp destination
DEST="$TMP/runtime"
sh "$ROOT/scripts/install-runtime.sh" "$ROOT" "$DEST" >/dev/null
test -f "$DEST/source-dir"
test -f "$DEST/scripts/update.sh"
test ! -e "$DEST/matugen/apply.sh"
test ! -e "$DEST/scripts/screenshot.sh"
test ! -e "$DEST/scripts/webapp.sh"
test ! -e "$DEST/scripts/privacy_watch.py"
test ! -e "$DEST/scripts/wallpaper_online.py"
test ! -e "$DEST/scripts/pickaccent.sh"
test ! -e "$DEST/scripts/wipeclipboard.sh"
test -d "$DEST/assets"
test -d "$DEST/schemes"

echo ok
