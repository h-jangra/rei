#!/usr/bin/env python3
"""Writes ~/.cache/rei/schemes.txt: for each colour scheme, the three main colours (primary, secondary, tertiary) it would
give the current wallpaper (or the accent colour) in the current mode. The settings window shows them as previews.

  schemes.py MODE [#ACCENT]

First line: the key it was made for (wallpaper and its mtime|mode|accent), so it is only done again when one of them changes.
"""
import json
import os
import re
import subprocess
import sys
import tempfile

SCHEMES = ["scheme-tonal-spot", "scheme-neutral", "scheme-content", "scheme-expressive", "scheme-fidelity",
           "scheme-fruit-salad", "scheme-monochrome", "scheme-rainbow", "scheme-vibrant", "scheme-smart"]
ROLES = ("primary", "secondary", "tertiary")
HEX = re.compile(r"^#[0-9a-fA-F]{6}$")
HOME = os.path.expanduser("~")
STATE = os.environ.get("XDG_STATE_HOME", HOME + "/.local/state") + "/rei"
CACHE = os.environ.get("XDG_CACHE_HOME", HOME + "/.cache") + "/rei"


def wallpaper_key(path):
    """The path plus what makes its content: a new picture at the same path must not reuse the old previews."""
    try:
        st = os.stat(path)
    except OSError:
        return path
    return f"{path}|{st.st_mtime_ns}|{st.st_size}"


def scheme_colors(kind, mode, wallpaper, accent):
    if accent:
        cmd = ["matugen", "color", "hex", accent, "--mode", mode, "--type", kind, "--dry-run", "-j", "hex"]
    else:
        cmd = ["matugen", "--source-color-index", "0", "image", wallpaper, "--mode", mode, "--type", kind, "--dry-run", "-j", "hex"]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=20)
    if p.returncode != 0:
        lines = (p.stderr or p.stdout).strip().splitlines()
        raise RuntimeError(lines[-1] if lines else f"matugen exited {p.returncode}")
    colors = json.loads(p.stdout)["colors"]
    out = []
    for role in ROLES:
        value = colors[role][mode]["color"]
        if not HEX.match(value):
            raise ValueError(f"{role} is not a hex color: {value!r}")
        out.append(value)
    return out


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "dark"
    accent = sys.argv[2] if len(sys.argv) > 2 else ""
    try:
        with open(STATE + "/wallpaper.txt") as f:
            wall = f.read().strip()
    except OSError:
        return
    if not wall:
        return
    key = "|".join((wallpaper_key(wall), mode, accent))
    os.makedirs(CACHE, exist_ok=True)
    path = CACHE + "/schemes.txt"
    try:
        with open(path) as f:
            if f.readline().strip() == key:
                return
    except OSError:
        pass
    lines = [key]
    failed = 0
    for kind in SCHEMES:
        use = "scheme-tonal-spot" if accent and kind == "scheme-neutral" else kind  # Neutral becomes tonal spot for accents, as in matugen/apply.sh
        try:
            lines.append("|".join([kind] + scheme_colors(use, mode, wall, accent)))
        except Exception as e:
            failed += 1
            print(f"schemes: {kind}: {e}", file=sys.stderr)
    fd, tmp = tempfile.mkstemp(dir=CACHE)
    with os.fdopen(fd, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, path)
    if failed == len(SCHEMES):
        print("schemes: no preview could be generated", file=sys.stderr)
        return 1


main()
