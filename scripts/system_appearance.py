#!/usr/bin/env python3
"""rei system appearance: list and apply the cursor theme, the icon theme and the fonts.

No KDE tools needed. A change is written everywhere an app might look:
  - GTK 3 / 4: ~/.config/gtk-3.0|gtk-4.0/settings.ini, and gsettings when it exists
  - the cursor for the compositor (MangoWC takes it from cursor_theme / cursor_size of ~/.config/mango/config.conf|config.toml, applied
    with `mmsg dispatch reload_config`) and for old / X11 apps (~/.icons/default/index.theme)
  - Qt: qt5ct / qt6ct, only when their config file is there
It does not touch the GTK theme (colors) on purpose.

Usage:
  system_appearance.py --list cursors|icons|fonts|mono
  system_appearance.py --get                      key=value lines
  system_appearance.py --set cursor THEME SIZE
  system_appearance.py --set icons THEME
  system_appearance.py --set font ui|mono FAMILY SIZE
"""
import configparser
import json
import os
import re
import shutil
import subprocess
import sys

HOME = os.path.expanduser("~")
DATA = os.environ.get("XDG_DATA_HOME", os.path.join(HOME, ".local/share"))
CONF = os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config"))
ICON_DIRS = ["/usr/share/icons", os.path.join(DATA, "icons"), os.path.join(HOME, ".icons")]


def run(*cmd):
    try:
        return subprocess.run(cmd, capture_output=True, text=True, timeout=8).stdout
    except Exception:
        return ""


def mangoconf_mod():
    """scripts/mangoconf.py (the house editor of the MangoWC config), or None when it is not importable."""
    try:
        here = os.path.dirname(os.path.abspath(__file__))
        if here not in sys.path:
            sys.path.insert(0, here)
        import mangoconf
        return mangoconf
    except ImportError:
        return None


def mango_cursor_values():
    """cursor_theme / cursor_size from rei.toml: the single source of truth for the pointer."""
    mc = mangoconf_mod()
    if mc is None:
        return {}
    glob = mc.file_globals(mc.REI_CONFIG)
    return {k: glob[k] for k in ("cursor_theme", "cursor_size") if k in glob}


def mango_cursor_set(theme, size):
    """MangoWC draws its pointer from cursor_theme / cursor_size: written to rei.toml (a candidate first, kept only when
    `mango -d -p` accepts it), then applied with `mmsg dispatch reload_config`."""
    mc = mangoconf_mod()
    if mc is None:
        return
    mc.set_raw_globals([("cursor_theme", json.dumps(theme)), ("cursor_size", str(size))])


def themes(kind):
    """Icon / cursor themes found on disk. A cursor theme has a cursors folder, an icon theme has directories listed."""
    out = set()
    for base in ICON_DIRS:
        if not os.path.isdir(base):
            continue
        for name in os.listdir(base):
            path = os.path.join(base, name)
            if not os.path.isdir(path) or name in ("default", "hicolor", "locolor"):
                continue
            if kind == "cursors":
                if os.path.isdir(os.path.join(path, "cursors")):
                    out.add(name)
            else:
                idx = os.path.join(path, "index.theme")
                if os.path.isfile(idx):
                    try:
                        with open(idx, errors="ignore") as f:
                            text = f.read()
                    except OSError:
                        continue
                    if re.search(r"^Directories=", text, re.M) and "-Dynamic-" not in name:
                        out.add(name)
    return sorted(out, key=str.lower)


def fonts(mono):
    text = run("fc-list", ":spacing=mono" if mono else ":", "family")
    fams = set()
    for line in text.splitlines():
        fam = line.split(",")[0].strip()
        if fam and not fam.startswith("."):
            fams.add(fam)
    return sorted(fams, key=str.lower)


# ---- reading
def gsettings_get(key):
    if not shutil.which("gsettings"):
        return ""
    return run("gsettings", "get", "org.gnome.desktop.interface", key).strip().strip("'")


def ini_get(key):
    for v in ("gtk-4.0", "gtk-3.0"):
        path = os.path.join(CONF, v, "settings.ini")
        if os.path.isfile(path):
            cp = configparser.ConfigParser(interpolation=None)
            cp.optionxform = str
            try:
                cp.read(path)
                if cp.has_option("Settings", key):
                    return cp.get("Settings", key)
            except configparser.Error:
                pass
    return ""


def split_font(spec, default_size=11):
    m = re.match(r"^(.*?)[ ,]+(\d+(?:\.\d+)?)$", spec.strip())
    if m:
        return m.group(1).strip(), int(float(m.group(2)))
    return spec.strip(), default_size


def get():
    cursor = gsettings_get("cursor-theme") or ini_get("gtk-cursor-theme-name") or "Adwaita"
    size = gsettings_get("cursor-size") or ini_get("gtk-cursor-theme-size") or "24"
    got = mango_cursor_values()  # rei.toml is the source of truth
    if "cursor_theme" not in got or "cursor_size" not in got:
        mc = mangoconf_mod()
        if mc is not None and mc.main_config():
            old = mc.effective_globals()  # migrate existing main-config/gsettings values into rei.toml once
            cursor = str(old.get("cursor_theme") or (got.get("cursor_theme") if "cursor_theme" in got else cursor))
            size = old.get("cursor_size") or (got.get("cursor_size") if "cursor_size" in got else size)
            mango_cursor_set(cursor, int(float(str(size))))
            got = {"cursor_theme": cursor, "cursor_size": int(float(str(size)))}
    cursor = got.get("cursor_theme") or cursor
    size = got.get("cursor_size") or size
    icons = gsettings_get("icon-theme") or ini_get("gtk-icon-theme-name")
    ui = gsettings_get("font-name") or ini_get("gtk-font-name")
    mono = gsettings_get("monospace-font-name")
    uf, us = split_font(ui or "Sans 11")
    mf, ms = split_font(mono or "Monospace 11")
    print(f"cursor={cursor}")
    print(f"cursorSize={int(float(str(size))) if str(size).replace('.', '', 1).lstrip('-').isdigit() else 24}")
    print(f"icons={icons}")
    print(f"font={uf}")
    print(f"fontSize={us}")
    print(f"mono={mf}")
    print(f"monoSize={ms}")


# ---- writing
def ini_set(values):
    for v in ("gtk-3.0", "gtk-4.0"):
        d = os.path.join(CONF, v)
        os.makedirs(d, exist_ok=True)
        path = os.path.join(d, "settings.ini")
        cp = configparser.ConfigParser(interpolation=None)
        cp.optionxform = str
        if os.path.isfile(path):
            try:
                cp.read(path)
            except configparser.Error:
                pass
        if not cp.has_section("Settings"):
            cp.add_section("Settings")
        for k, val in values.items():
            cp.set("Settings", k, str(val))
        with open(path, "w") as f:
            cp.write(f, space_around_delimiters=False)


def gsettings_set(key, value):
    if shutil.which("gsettings"):
        run("gsettings", "set", "org.gnome.desktop.interface", key, str(value))


def gsettings_reset(key):
    if shutil.which("gsettings"):
        run("gsettings", "reset", "org.gnome.desktop.interface", key)


def qt_set(section, key, value):
    """qt5ct / qt6ct: only when the app has made its file (we do not create a Qt setup out of nothing)."""
    for app in ("qt5ct", "qt6ct"):
        path = os.path.join(CONF, app, f"{app}.conf")
        if not os.path.isfile(path):
            continue
        cp = configparser.ConfigParser(interpolation=None)
        cp.optionxform = str
        try:
            cp.read(path)
        except configparser.Error:
            continue
        if not cp.has_section(section):
            cp.add_section(section)
        cp.set(section, key, value)
        with open(path, "w") as f:
            cp.write(f, space_around_delimiters=False)


def set_cursor(theme, size):
    gsettings_set("cursor-theme", theme)
    gsettings_set("cursor-size", str(size))
    ini_set({"gtk-cursor-theme-name": theme, "gtk-cursor-theme-size": str(size)})
    d = os.path.join(HOME, ".icons", "default")
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "index.theme"), "w") as f:
        f.write(f"[Icon Theme]\nName=Default\nComment=Default cursor theme (rei)\nInherits={theme}\n")
    # Qt / KDE apps read kcminputrc
    for kw in ("kwriteconfig6", "kwriteconfig5"):
        if shutil.which(kw):
            run(kw, "--file", "kcminputrc", "--group", "Mouse", "--key", "cursorTheme", theme)
            run(kw, "--file", "kcminputrc", "--group", "Mouse", "--key", "cursorSize", str(size))
            break
    # XDG/Wayland sessions read these from the environment; keep a drop-in for next login.
    envd = os.path.join(CONF, "environment.d")
    os.makedirs(envd, exist_ok=True)
    with open(os.path.join(envd, "50-rei-cursor.conf"), "w") as f:
        f.write(f"XCURSOR_THEME={theme}\nXCURSOR_SIZE={size}\n")
    mango_cursor_set(theme, size)


def set_icons(theme):
    gsettings_set("icon-theme", theme)
    ini_set({"gtk-icon-theme-name": theme})
    qt_set("Appearance", "icon_theme", theme)
    for kw in ("kwriteconfig6", "kwriteconfig5"):
        if shutil.which(kw):
            run(kw, "--file", "kdeglobals", "--group", "Icons", "--key", "Theme", theme)
            break


def set_font(which, family, size):
    if which == "ui":
        gsettings_set("font-name", f"{family} {size}")
        ini_set({"gtk-font-name": f"{family} {size}"})
        qt_set("Fonts", "general", f'"{family},{size},-1,5,50,0,0,0,0,0"')
        for kw in ("kwriteconfig6", "kwriteconfig5"):
            if shutil.which(kw):
                run(kw, "--file", "kdeglobals", "--group", "General", "--key", "font", f"{family},{size},-1,5,50,0,0,0,0,0")
                break
    else:
        gsettings_set("monospace-font-name", f"{family} {size}")
        qt_set("Fonts", "fixed", f'"{family},{size},-1,5,50,0,0,0,0,0"')
        for kw in ("kwriteconfig6", "kwriteconfig5"):
            if shutil.which(kw):
                run(kw, "--file", "kdeglobals", "--group", "General", "--key", "fixed", f"{family},{size},-1,5,50,0,0,0,0,0")
                break


def main(argv):
    if len(argv) >= 2 and argv[0] == "--list":
        kind = argv[1]
        items = themes("cursors") if kind == "cursors" else themes("icons") if kind == "icons" else fonts(kind == "mono")
        print("\n".join(items))
    elif argv[:1] == ["--get"]:
        get()
    elif len(argv) >= 4 and argv[:2] == ["--set", "cursor"]:
        set_cursor(argv[2], int(argv[3]))
    elif len(argv) >= 3 and argv[:2] == ["--set", "icons"]:
        set_icons(argv[2])
    elif len(argv) >= 5 and argv[:2] == ["--set", "font"]:
        set_font(argv[2], argv[3], int(argv[4]))
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
