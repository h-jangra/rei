#!/usr/bin/env python3
"""MangoWC options for the rei settings page (Settings -> Mango).

  mangoconf.py --dump KEY...                print "KEY=VALUE" for each option (what the main config says, or the default)
  mangoconf.py --set KEY VALUE [KEY VALUE]  save into the main MangoWC config and reload it
  mangoconf.py --reset KEY...               remove the keys from the main config (MangoWC's defaults come back)
  mangoconf.py --restore                    put the main config back as it was before the first change made from here
  mangoconf.py --status                     "ok", or "error: ..." for the last change

The keys live in the main config itself (~/.config/mango/config.conf, or config.toml when there is no .conf — MangoWC looks up its .conf first): a sourced
snippet cannot override a key the main file already sets (the main file wins), so the page edits the file you run.
Before its first change a copy of that file is kept in ~/.local/state/rei/mango-baseline (--restore puts it back).
Every change is first written to a candidate copy and checked with `mango -d -p`; when MangoWC would refuse it, the
main config is left untouched and the status says why. A saved change is applied at once with
`mmsg dispatch reload_config` (only inside a MangoWC session).
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

try:
    import tomllib
except ModuleNotFoundError:  # python < 3.11: dump falls back to the line parser below
    tomllib = None

HOME = os.path.expanduser("~")
CONFIG_DIR = os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config")) + "/mango"
STATE_DIR = os.path.join(os.environ.get("XDG_STATE_HOME", os.path.join(HOME, ".local", "state")), "rei")
BASELINE = os.path.join(STATE_DIR, "mango-baseline")
STATUS = os.path.join(STATE_DIR, "mango-status.txt")

# mango config key -> value kind as MangoWC writes it
MANGO_TYPES = {
    "gap_inner_horizontal": "int", "gap_inner_vertical": "int", "gap_outer_horizontal": "int", "gap_outer_vertical": "int",
    "smart_gaps": "bool", "default_master_factor": "float", "default_master_count": "int", "new_is_master": "bool",
    "tag_num": "int", "scroller_default_proportion": "float",
    "border_radius": "int", "border_px": "int", "focus_color": "color", "border_color": "color",
    "shadows": "bool", "layer_shadows": "bool", "shadows_blur": "int", "blur": "bool",
    "sloppy_focus": "bool", "warp_cursor": "bool", "focus_on_activate": "bool",
    "no_border_when_single": "bool", "no_radius_when_single": "bool",
    "animations": "bool", "animation_duration_move": "int", "animation_duration_open": "int",
    "animation_duration_tag": "int", "animation_duration_close": "int",
    "repeat_delay": "int", "repeat_rate": "int", "xkb_rules_layout": "str", "xkb_rules_variant": "str",
    "numlock_on": "bool", "mouse_natural_scrolling": "bool", "trackpad_natural_scrolling": "bool", "tap_to_click": "bool",
    "cursor_size": "int",
}

# page key -> (kind, lo, hi, mango keys, default). Kinds: int, bool, percent (a slider of % shown on the page),
# anim (off/fast/normal/slow over the four durations), color (#rrggbb[aa] or 0x…), text.
KEYS = {
    "gapsIn": ("int", 0, 40, ("gap_inner_horizontal", "gap_inner_vertical")),
    "gapsOut": ("int", 0, 60, ("gap_outer_horizontal", "gap_outer_vertical")),
    "smartGaps": ("bool", ("smart_gaps",)),
    "masterFactor": ("percent", 5, 95, ("default_master_factor",)),
    "masterCount": ("int", 0, 4, ("default_master_count",)),
    "newIsMaster": ("bool", ("new_is_master",)),
    "tag_num": ("int", 1, 31, ("tag_num",)),
    "scrollerProportion": ("percent", 10, 100, ("scroller_default_proportion",)),
    "radius": ("int", 0, 40, ("border_radius",)),
    "borderPx": ("int", 0, 10, ("border_px",)),
    "borderActive": ("color", ("focus_color",)),
    "borderInactive": ("color", ("border_color",)),
    "shadows": ("bool", ("shadows",)),
    "shadowBlur": ("int", 0, 40, ("shadows_blur",)),
    "blur": ("bool", ("blur",)),
    "follow": ("bool", ("sloppy_focus",)),
    "warpCursor": ("bool", ("warp_cursor",)),
    "focusOnActivate": ("bool", ("focus_on_activate",)),
    "noBorderSingle": ("bool", ("no_border_when_single",)),
    "noRadiusSingle": ("bool", ("no_radius_when_single",)),
    "anim": ("anim",),
    "repeatDelay": ("int", 100, 1000, ("repeat_delay",)),
    "repeatRate": ("int", 5, 100, ("repeat_rate",)),
    "kbLayout": ("text", ("xkb_rules_layout",)),
    "kbVariant": ("text", ("xkb_rules_variant",)),
    "numlock": ("bool", ("numlock_on",)),
    "mouseNatural": ("bool", ("mouse_natural_scrolling",)),
    "trackpadNatural": ("bool", ("trackpad_natural_scrolling",)),
    "tapToClick": ("bool", ("tap_to_click",)),
    "cursorSize": ("int", 8, 64, ("cursor_size",)),
}
ANIM_KEYS = ("animation_duration_move", "animation_duration_open", "animation_duration_tag", "animation_duration_close")
ANIM_PRESETS = {
    "fast": (250, 200, 175, 400),
    "normal": (500, 400, 350, 800),
    "slow": (1000, 800, 700, 1600),
}
# MangoWC's own defaults (its /etc/mango example config), shown while the main config does not set a key
DEFAULTS = {
    "gap_inner_horizontal": 5, "gap_inner_vertical": 5, "gap_outer_horizontal": 10, "gap_outer_vertical": 10,
    "smart_gaps": 0, "default_master_factor": 0.55, "default_master_count": 1, "new_is_master": 1,
    "tag_num": 9, "scroller_default_proportion": 0.8,
    "border_radius": 6, "border_px": 4, "shadows": 0, "layer_shadows": 0, "shadows_blur": 15, "blur": 0,
    "sloppy_focus": 1, "warp_cursor": 1, "focus_on_activate": 1, "no_border_when_single": 0, "no_radius_when_single": 0,
    "animations": 1, "animation_duration_move": 500, "animation_duration_open": 400,
    "animation_duration_tag": 350, "animation_duration_close": 800,
    "repeat_delay": 600, "repeat_rate": 25, "xkb_rules_layout": "us", "xkb_rules_variant": "",
    "numlock_on": 0, "mouse_natural_scrolling": 0, "trackpad_natural_scrolling": 0, "tap_to_click": 1,
    "cursor_size": 24,
}


def read(path):
    try:
        with open(path, encoding="utf-8") as f:
            return f.read()
    except OSError:
        return None


def write_atomic(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".mangoconf-")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(tmp, path)


def set_status(text):
    try:
        os.makedirs(STATE_DIR, exist_ok=True)
        with open(STATUS, "w", encoding="utf-8") as f:
            f.write(text + "\n")
    except OSError:
        pass


def main_config():
    """The MangoWC config this session runs: the .conf when there is one, else the .toml (MangoWC's own lookup order)."""
    for name in ("config.conf", "config.toml"):
        path = os.path.join(CONFIG_DIR, name)
        if os.path.isfile(path):
            return path
    return None


# ---- reading the main config
def scan_globals(text, is_toml):
    """Typed [global] values from a line scan. MangoWC takes the last value of a duplicated key, so the scan does too."""
    lines = text.splitlines()
    if is_toml:
        start, end = find_global_span(lines, True)
        if start is None:
            return {}
        lines = lines[start:end]
    out = {}
    for line in lines:
        m = re.match(r"\s*([a-z_]+)\s*=\s*(.+?)\s*(?:#.*)?$", line)
        if m and m.group(1) in MANGO_TYPES:
            out[m.group(1)] = convert_conf(m.group(2).strip(), MANGO_TYPES[m.group(1)])
    return out


def effective_globals(path):
    """The [global] values of the main config (typed), from tomllib for .toml, a line scan for .conf.

    A .toml tomllib refuses (MangoWC's parser is lenient — it accepts duplicate keys, last one wins) falls back to the
    same line scan, so the page shows what the compositor runs instead of defaults."""
    text = read(path)
    if text is None:
        return {}
    name = os.path.basename(path)
    if name.endswith(".toml") and tomllib is not None:
        try:
            data = tomllib.loads(text)
        except ValueError:
            return scan_globals(text, True)
        glob = data.get("global", {})
        return {k: glob[k] for k in MANGO_TYPES if k in glob}
    return scan_globals(text, name.endswith(".toml"))


def convert_conf(raw, kind):
    raw = raw.strip().strip('"')
    try:
        if kind == "bool":
            return 1 if raw in ("1", "true", "on") else 0
        if kind == "int":
            return int(raw, 0)
        if kind == "float":
            return float(raw)
        if kind == "color":
            return "0x%08x" % (int(raw, 16) & 0xFFFFFFFF)
    except ValueError:
        return raw
    return raw


def dump_value(key, glob):
    spec = KEYS[key]
    kind = spec[0]
    if kind == "anim":
        if not glob.get("animations", DEFAULTS["animations"]):
            return "off"
        move = glob.get("animation_duration_move", DEFAULTS["animation_duration_move"])
        return "fast" if move <= 300 else ("slow" if move >= 600 else "normal")
    keys = spec[-1]
    if kind == "int":
        return str(glob.get(keys[0], DEFAULTS.get(keys[0], "")))
    if kind == "bool":
        return "1" if glob.get(keys[0], DEFAULTS.get(keys[0], 0)) else "0"
    if kind == "percent":
        return str(round(float(glob.get(keys[0], DEFAULTS.get(keys[0], 0))) * 100))
    if kind == "color":
        v = glob.get(keys[0], "")
        if isinstance(v, int):
            return "#%08x" % (v & 0xFFFFFFFF)
        return str(v)
    return str(glob.get(keys[0], DEFAULTS.get(keys[0], "")))  # text


# ---- writing the main config
def render_value(mkey, value, is_toml):
    kind = MANGO_TYPES[mkey]
    if kind == "float":
        return ("%g" % value)
    if kind == "str":
        return json.dumps(value) if is_toml else value
    return str(value)  # int, bool (1/0), color (0x…): the same in both formats


def find_global_span(lines, is_toml):
    if not is_toml:
        return 0, len(lines)
    start = end = None
    for i, line in enumerate(lines):
        m = re.match(r"\s*\[([^\]]+)\]", line)
        if m:
            if m.group(1).strip() == "global" and start is None:
                start = i + 1
            elif start is not None and end is None:
                end = i
                break
    if start is None:
        return None, None
    return start, (end if end is not None else len(lines))


def set_key(lines, mkey, rendered, is_toml):
    pat = re.compile(r"^(\s*)" + re.escape(mkey) + r"\s*=")
    start, end = find_global_span(lines, is_toml)
    if start is None:  # no [global] yet: make one at the top
        lines[0:0] = ["[global]", "%s = %s" % (mkey, rendered) if is_toml else "%s=%s" % (mkey, rendered), ""]
        return lines
    found = False
    for i in range(start, end):  # every match: MangoWC takes the last value of a duplicated key, so a leftover earlier line must not win
        if pat.match(lines[i]):
            lines[i] = ("%s%s = %s" % (lines[i][:len(lines[i]) - len(lines[i].lstrip())], mkey, rendered) if is_toml
                        else "%s=%s" % (mkey, rendered))
            found = True
    if found:
        return lines
    line = "%s = %s" % (mkey, rendered) if is_toml else "%s=%s" % (mkey, rendered)
    lines.insert(end, line)
    return lines


def reset_key(lines, mkey, is_toml):
    pat = re.compile(r"^\s*" + re.escape(mkey) + r"\s*=")
    if is_toml:
        start, end = find_global_span(lines, is_toml)
        if start is None:
            return lines
        span = range(start, end)
    else:
        span = range(len(lines))
    return [l for i, l in enumerate(lines) if i not in span or not pat.match(l)]


def keep_baseline(main):
    if os.path.isdir(BASELINE) or not os.path.isfile(main):
        return
    os.makedirs(BASELINE, exist_ok=True)
    shutil.copy2(main, os.path.join(BASELINE, os.path.basename(main)))


def validate(path, original_text, is_toml):
    """(True, "") when MangoWC accepts the candidate, else (False, the reason)."""
    if is_toml and tomllib is not None:
        try:
            tomllib.loads(original_text)
        except ValueError:
            pass  # the file as it stands is not strict TOML (MangoWC's parser is lenient): skip this check
        else:
            try:
                tomllib.loads(read(path) or "")
            except ValueError as e:
                return False, "not valid TOML after the change: %s" % e
    try:
        p = subprocess.run(["mango", "-d", "-c", path, "-p"], capture_output=True, text=True, timeout=20)
        out = re.sub(r"\x1b\[[0-9;]*m", "", p.stdout + p.stderr)
    except (OSError, subprocess.TimeoutExpired) as e:
        return False, "mango -p did not run: %s" % e
    for line in out.splitlines():
        if "[ERROR]" in line:
            msg = line.split("[ERROR]", 1)[1].strip(" :")
            return False, msg[:240] or "MangoWC refused the config"
    return True, ""


def reload_mango():
    if not os.environ.get("MANGO_INSTANCE_SIGNATURE"):
        return  # not inside a MangoWC session (a test, or another compositor): nothing to reload
    try:
        subprocess.run(["mmsg", "dispatch", "reload_config"], capture_output=True, text=True, timeout=5)
    except (OSError, subprocess.TimeoutExpired):
        pass


def commit(get_lines):
    """Builds the new main config with get_lines(lines, is_toml), keeps it only when MangoWC accepts it."""
    main = main_config()
    if main is None:
        set_status("error: no config.conf or config.toml found in ~/.config/mango")
        print("error: no MangoWC config found in ~/.config/mango")
        return False
    is_toml = main.endswith(".toml")
    original = read(main) or ""
    lines = get_lines(original.splitlines(), is_toml)
    text = "\n".join(lines)
    if original.endswith("\n") or not text.endswith("\n"):
        text += "\n"
    fd, cand = tempfile.mkstemp(dir=os.path.dirname(main), prefix=".mangoconf-check-")
    os.close(fd)
    write_atomic(cand, text)
    ok, why = validate(cand, original, is_toml)
    if not ok:
        try:
            os.remove(cand)
        except OSError:
            pass
        set_status("error: " + why)
        print("error: " + why)
        return False
    keep_baseline(main)
    os.replace(cand, main)
    set_status("ok")
    reload_mango()
    return True


def parse_value(key, raw):
    spec = KEYS[key]
    kind = spec[0]
    if kind == "bool":
        return 1 if raw in ("1", "true", "on", "yes") else 0
    if kind == "int":
        return max(spec[1], min(spec[2], int(float(raw))))
    if kind == "percent":
        return max(spec[1], min(spec[2], int(float(raw)))) / 100.0
    if kind == "color":
        if not re.fullmatch(r"(#|0x)[0-9a-fA-F]{6}([0-9a-fA-F]{2})?", raw):
            raise ValueError("%s must be a colour like #rrggbb" % key)
        digits = raw.lstrip("#").replace("0x", "").replace("0X", "")
        if len(digits) == 6:
            digits += "ff"
        return "0x" + digits.lower()
    if kind == "text":
        if not re.fullmatch(r"[A-Za-z0-9_.,-]{0,40}", raw):
            raise ValueError("%s may only have letters, digits and . , - _" % key)
        return raw
    if kind == "anim":
        if raw not in ("off", "fast", "normal", "slow"):
            raise ValueError("anim must be one of off, fast, normal, slow")
        return raw
    raise ValueError("unknown option " + key)


def cmd_set(args):
    changes = []
    for i in range(0, len(args) - 1, 2):
        k = args[i]
        if k not in KEYS:
            print("error: unknown option " + k)
            return 1
        try:
            changes.append((k, parse_value(k, args[i + 1])))
        except ValueError as e:
            print("error: %s" % e)
            return 1

    def apply(lines, is_toml):
        for key, value in changes:
            spec = KEYS[key]
            if spec[0] == "anim":
                if value == "off":
                    lines = set_key(lines, "animations", render_value("animations", 0, is_toml), is_toml)
                else:
                    lines = set_key(lines, "animations", render_value("animations", 1, is_toml), is_toml)
                    for mk, dv in zip(ANIM_KEYS, ANIM_PRESETS[value]):
                        lines = set_key(lines, mk, render_value(mk, dv, is_toml), is_toml)
            elif spec[0] == "text" and value == "":
                for mk in spec[-1]:
                    lines = reset_key(lines, mk, is_toml)
            else:
                for mk in spec[-1]:
                    lines = set_key(lines, mk, render_value(mk, value, is_toml), is_toml)
        return lines

    return 0 if commit(apply) else 1


def cmd_reset(keys):
    for k in keys:
        if k not in KEYS:
            print("error: unknown option " + k)
            return 1

    def apply(lines, is_toml):
        for key in keys:
            spec = KEYS[key]
            mkeys = ANIM_KEYS + ("animations",) if spec[0] == "anim" else spec[-1]
            for mk in mkeys:
                lines = reset_key(lines, mk, is_toml)
        return lines

    return 0 if commit(apply) else 1


def cmd_restore():
    if not os.path.isdir(BASELINE):
        print("nothing to restore")
        return 0
    saved = None
    for name in ("config.conf", "config.toml"):
        p = os.path.join(BASELINE, name)
        if os.path.isfile(p):
            saved = (name, read(p))
            break
    if saved is None:
        print("nothing to restore")
        return 0
    name, text = saved
    dest = os.path.join(CONFIG_DIR, name)
    fd, cand = tempfile.mkstemp(dir=CONFIG_DIR, prefix=".mangoconf-check-")
    os.close(fd)
    write_atomic(cand, text)
    ok, why = validate(cand, text, dest.endswith(".toml"))
    if not ok:
        try:
            os.remove(cand)
        except OSError:
            pass
        set_status("error: " + why)
        print("error: " + why)
        return 1
    os.replace(cand, dest)
    shutil.rmtree(BASELINE, ignore_errors=True)
    set_status("ok")
    reload_mango()
    return 0


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    a, rest = argv[0], argv[1:]
    if a == "--dump":
        path = main_config()
        glob = effective_globals(path) if path else {}
        for k in rest:
            if k in KEYS:
                print("%s=%s" % (k, dump_value(k, glob)))
    elif a == "--set":
        return cmd_set(rest)
    elif a == "--reset":
        return cmd_reset(rest)
    elif a == "--restore":
        return cmd_restore()
    elif a == "--status":
        print((read(STATUS) or "ok").strip())
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
