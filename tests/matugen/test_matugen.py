#!/usr/bin/env python3
"""The palette pipeline: matugen/apply.sh, named_scheme.py and schemes.py.

Runs the real scripts against real images in a throwaway XDG sandbox, so the machine's
own settings and palette are never touched.
"""
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
APPLY = ROOT / "matugen" / "apply.sh"
NAMED = ROOT / "matugen" / "named_scheme.py"
SCHEMES = ROOT / "matugen" / "schemes.py"
HEX = set("0123456789abcdefABCDEF")


def png(path, rgb, width=16, height=16):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + bytes(rgb) * width for _ in range(height))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def is_hex(value):
    return isinstance(value, str) and len(value) == 7 and value[0] == "#" and set(value[1:]) <= HEX


class Sandbox:
    def __init__(self):
        self.root = Path(tempfile.mkdtemp(prefix="rei-matugen-test-"))
        self.home = self.root / "home"
        self.data = self.root / "data"
        self.state = self.root / "state" / "rei"
        self.config = self.root / "config"
        self.cache = self.root / "cache"
        self.bin = self.root / "bin"
        for d in (self.home, self.data, self.state / "generated", self.config, self.cache, self.bin):
            d.mkdir(parents=True)
        self.fake("rei-greet", "exit 0\n")
        self.fake("notify-send", f'printf "%s\\n" "$*" >> "{self.root}/notify.log"\n')
        self.env = os.environ.copy()
        self.env.update({
            "HOME": str(self.home),
            "XDG_DATA_HOME": str(self.data),
            "XDG_STATE_HOME": str(self.root / "state"),
            "XDG_CONFIG_HOME": str(self.config),
            "XDG_CACHE_HOME": str(self.cache),
            "PATH": str(self.bin) + os.pathsep + os.environ.get("PATH", ""),
        })
        self.colors = self.state / "generated" / "colors.json"
        self.palette = self.state / "generated" / "palette.json"
        self.wallpaper_txt = self.state / "wallpaper.txt"
        self.red = self.root / "red.png"
        self.blue = self.root / "blue.png"
        png(self.red, (220, 40, 40))
        png(self.blue, (30, 70, 220))

    def fake(self, name, body):
        path = self.bin / name
        path.write_text("#!/bin/sh\n" + body)
        path.chmod(0o755)

    def apply(self, wallpaper, mode="dark", scheme="scheme-tonal-spot", accent="", theme="", picks=("", "", ""),
              source=None, action="palette-only", check=True):
        cmd = ["bash", str(APPLY), str(wallpaper), mode, scheme, accent, theme, *picks,
               str(wallpaper if source is None else source), action]
        p = subprocess.run(cmd, env=self.env, capture_output=True, text=True, timeout=90)
        if check and p.returncode != 0:
            raise AssertionError(f"apply.sh failed ({p.returncode}): {p.stderr}\n{p.stdout}")
        return p

    def palette_colors(self):
        return json.loads(self.colors.read_text())

    def cleanup(self):
        shutil.rmtree(self.root, ignore_errors=True)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def test_palette_follows_the_wallpaper(sb):
    sb.apply(sb.red)
    red = sb.palette_colors()
    sb.apply(sb.blue)
    blue = sb.palette_colors()
    assert red != blue, "two different wallpapers produced the same palette"
    assert json.loads(sb.palette.read_text())["source"] == str(sb.blue)


def test_named_theme_still_applies(sb):
    sb.apply(sb.red, theme="catppuccin", picks=("yellow", "green", "blue"))
    colors = sb.palette_colors()
    assert colors["surface"].lower() == "#1e1e2e", colors["surface"]
    assert json.loads(sb.palette.read_text())["theme"] == "catppuccin"
    # A later wallpaper pick asks for the wallpaper palette (empty theme) and gets it.
    sb.apply(sb.blue)
    assert sb.palette_colors() != colors


def test_named_scheme_is_validated(sb):
    out = sb.root / "named.json"
    env = dict(sb.env, REI_COLORS_OUT=str(out))
    p = subprocess.run([sys.executable, "-I", str(NAMED), "--apply", "catppuccin", "dark"], env=env, capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    data = json.loads(out.read_text())
    assert data["surface"].lower() == "#1e1e2e"
    assert all(is_hex(v) for v in data.values())
    # A theme file with an accent name that is not a colour must be rejected, not written.
    themes = sb.data / "rei" / "themes"
    themes.mkdir(parents=True)
    bad = json.loads((ROOT / "schemes" / "catppuccin.json").read_text())
    bad["name"] = "Broken"
    bad["dark"]["accents"]["yellow"] = "not-a-color"
    (themes / "broken.json").write_text(json.dumps(bad))
    p = subprocess.run([sys.executable, "-I", str(NAMED), "--apply", "broken", "dark"], env=env, capture_output=True, text=True)
    assert p.returncode != 0
    assert json.loads(out.read_text())["surface"].lower() == "#1e1e2e", "a failed theme overwrote the palette"


def test_failure_keeps_the_applied_palette(sb):
    sb.apply(sb.red)
    before_colors = digest(sb.colors)
    before_source = json.loads(sb.palette.read_text())["source"]
    text = sb.root / "not-an-image.txt"
    text.write_text("this is not a wallpaper\n")
    p = sb.apply(text, check=False)
    assert p.returncode != 0, "a wallpaper matugen cannot read must fail"
    assert digest(sb.colors) == before_colors, "a failed generation replaced the palette"
    assert json.loads(sb.palette.read_text())["source"] == before_source
    assert "error" in (sb.state / "matugen.log").read_text()
    assert (sb.root / "notify.log").exists(), "the failure was not reported"
    # A path that does not exist fails the same way, without touching the palette.
    p = sb.apply(sb.root / "missing.png", check=False)
    assert p.returncode != 0
    assert digest(sb.colors) == before_colors


def test_unknown_theme_does_not_silently_fall_back(sb):
    sb.apply(sb.red)
    before = digest(sb.colors)
    p = sb.apply(sb.blue, theme="theme-that-does-not-exist", check=False)
    assert p.returncode != 0
    assert digest(sb.colors) == before


def test_scheme_previews_follow_the_wallpaper_content(sb):
    if shutil.which("matugen") is None:
        return
    sb.wallpaper_txt.write_text(str(sb.red) + "\n")
    cache = sb.cache / "rei" / "schemes.txt"
    p = subprocess.run([sys.executable, str(SCHEMES), "dark"], env=sb.env, capture_output=True, text=True, timeout=120)
    assert p.returncode == 0, p.stderr
    first = cache.read_text().splitlines()
    assert len(first) > 1, f"no scheme preview was generated: {p.stderr}"
    # Same path, new picture: the cache key must notice, or the previews stay wrong.
    png(sb.red, (20, 200, 120))
    p = subprocess.run([sys.executable, str(SCHEMES), "dark"], env=sb.env, capture_output=True, text=True, timeout=120)
    assert p.returncode == 0, p.stderr
    second = cache.read_text().splitlines()
    assert second[0] != first[0], "the preview cache did not follow the wallpaper's content"
    assert len(second) > 1


def main():
    if shutil.which("matugen") is None:
        print("matugen is not installed: skipping")
        return 0
    sb = Sandbox()
    try:
        tests = [v for k, v in sorted(globals().items()) if k.startswith("test_")]
        for test in tests:
            test(sb)
            print(f"ok {test.__name__}")
    finally:
        sb.cleanup()
    print(f"{len(tests)} tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
