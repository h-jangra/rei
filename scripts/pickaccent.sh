#!/usr/bin/env bash
# Pick any colour on screen with hyprpicker and make it the shell's accent colour (Esc cancels).
hex="$(hyprpicker -b -f hex 2>/dev/null | head -n1)"
[[ "$hex" =~ ^#[0-9a-fA-F]{6}$ ]] || exit 0
hex="${hex,,}"
bin="$(command -v rei || true)"
[ -n "$bin" ] || exit 0
"$bin" "set accent $hex" >/dev/null 2>&1
# The selector's pipette also uses the colour as the pattern wallpaper's background.
if [[ "${1:-}" == "--pattern" ]]; then
    "$bin" "set patternBackground $hex" >/dev/null 2>&1
fi
