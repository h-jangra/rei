#!/usr/bin/env python3
"""MangoWC options for the rei settings page (Settings -> Mango).

  mangoconf.py --dump KEY...                print "KEY=VALUE" for each option (rei.toml, the main config, or the default)
  mangoconf.py --set KEY VALUE [KEY VALUE]  save into ~/.config/mango/rei.toml and reload MangoWC
  mangoconf.py --reset KEY...               remove the keys from rei.toml (what the main config or MangoWC says comes back)
  mangoconf.py --import FILE                merge FILE's [global] settings into rei.toml
  mangoconf.py --export FILE                write a standalone config.toml: the main config with rei.toml applied
  mangoconf.py --status                     "ok", or "error: ..." for the last change

Rei never edits MangoWC's own config for a setting. Everything it manages lives in ~/.config/mango/rei.toml,
and config.toml gets one `source` line (at the end of [global], so the sourced values win) that loads it.
Every change is written to a candidate first and checked with `mango -d -p`; when MangoWC would refuse it the
candidate is dropped and the status says why. A saved change is applied at once with
`mmsg dispatch reload_config` (only inside a MangoWC session).
"""
import json
import os
import re
import subprocess
import sys
import tempfile

try:
    import tomllib
except ModuleNotFoundError:  # python < 3.11: dump falls back to the line parser below
    tomllib = None

HOME = os.path.expanduser("~")
CONFIG_DIR = os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config")) + "/mango"
REI_CONFIG = os.path.join(CONFIG_DIR, "rei.toml")
STATE_DIR = os.path.join(os.environ.get("XDG_STATE_HOME", os.path.join(HOME, ".local", "state")), "rei")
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
    "cursor_theme": "str",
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
    "monitorScale": ("monitorScale", 50, 300, ("monitor_rule",)),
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
    "cursor_theme": "Adwaita",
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


# ---- reading the main config and rei.toml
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


def file_globals(path):
    """The raw [global] values of one file (tomllib for .toml, a line scan otherwise)."""
    text = read(path)
    if text is None:
        return {}
    if path.endswith(".toml") and tomllib is not None:
        try:
            data = tomllib.loads(text)
        except ValueError:
            return scan_globals(text, True)
        return dict(data.get("global", {}))
    return scan_globals(text, path.endswith(".toml"))


def effective_globals(path=None):
    """What MangoWC runs: the main config's [global], then rei.toml over it (it is sourced last).

    Values are typed for the keys the page edits, and raw for the rest. A .toml tomllib refuses (MangoWC's parser
    is lenient) falls back to a line scan, so the page shows what the compositor runs instead of defaults."""
    path = path or main_config()
    glob = file_globals(path) if path else {}
    glob.update(file_globals(REI_CONFIG))
    typed = {}
    for k, v in glob.items():
        kind = MANGO_TYPES.get(k)
        typed[k] = v if kind is None or not isinstance(v, str) else convert_conf(v, kind)
    return typed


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


# ---- monitor scale: a monitor_rule in rei.toml (name:<monitor>,scale:<n>)
def monitors():
    """(name, scale, focused) of each monitor from mmsg, or [] outside a Mango session."""
    try:
        out = subprocess.run(["mmsg", "get", "all-monitors"], capture_output=True, text=True, timeout=5).stdout
        return [(str(m.get("name", "")), float(m.get("scale") or 1), bool(m.get("active"))) for m in json.loads(out).get("monitors", [])]
    except (OSError, subprocess.TimeoutExpired, ValueError, AttributeError, TypeError):
        return []


def current_monitor():
    """(name, scale) of the focused monitor, or the first one."""
    mons = monitors()
    name, scale, _ = next((m for m in mons if m[2]), mons[0] if mons else ("", 1, True))
    return name, scale


def rule_fields(rule):
    return [tuple(t.split(":", 1)) for t in rule.split(",") if ":" in t]


def rule_matches(rule, name):
    fields = dict(rule_fields(rule))
    if "name" in fields:
        try:
            return re.search(fields["name"], name) is not None
        except re.error:
            return fields["name"] == name
    return not any(k in fields for k in ("make", "model", "serial"))


def set_rule_scale(lines, name, scale):
    """Set scale on the first monitor_rule that matches `name` (or add one), as one TOML key in [global]. scale None removes it."""
    # shortcut: one monitor_rule per line, fields split on commas; a multi-line array is left alone (and the
    # change is refused by the validation), split it if a config ever writes one.
    start, end = find_global_span(lines, True)
    if start is None:
        lines[0:0] = ["[global]"]
        start, end = 0, 1
    rules = []
    for line in lines[start:end]:
        m = re.match(r"\s*monitor_rule\s*=\s*(.+)$", line)
        if not m:
            continue
        try:
            v = tomllib.loads("v = " + m.group(1))["v"]
        except (ValueError, KeyError, TypeError):
            continue
        rules += [v] if isinstance(v, str) else [str(x) for x in v] if isinstance(v, list) else []
    idx = next((i for i, r in enumerate(rules) if rule_matches(r, name)), None)
    if idx is None:
        if scale is not None:
            rules.append("name:^%s$,scale:%g" % (re.escape(name or ".*").replace("\\-", "-"), scale))
    else:
        fields = [f for f in rule_fields(rules[idx]) if f[0] != "scale"]
        if scale is not None:
            fields.append(("scale", "%g" % scale))
        if any(k not in ("name", "make", "model", "serial") for k, _ in fields):
            rules[idx] = ",".join("%s:%s" % f for f in fields)
        else:
            del rules[idx]
    lines = [l for i, l in enumerate(lines) if i not in range(start, end) or not re.match(r"\s*monitor_rule\s*=", l)]
    start, end = find_global_span(lines, True)
    if rules:
        rendered = json.dumps(rules[0]) if len(rules) == 1 else "[" + ", ".join(json.dumps(r) for r in rules) + "]"
        lines.insert(end, "monitor_rule = " + rendered)
    return lines


def dump_value(key, glob):
    spec = KEYS[key]
    kind = spec[0]
    if kind == "monitorScale":
        return str(round(current_monitor()[1] * 100))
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
        lines[0:0] = ["[global]", "%s = %s" % (mkey, rendered) if is_toml else "%s=%s" % (mkey, rendered)]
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
    if p.returncode != 0:
        return False, (out.strip().splitlines()[-1][:240] if out.strip() else "mango -p exited with status %d" % p.returncode)
    return True, ""


def reload_mango():
    if not os.environ.get("MANGO_INSTANCE_SIGNATURE"):
        return  # not inside a MangoWC session (a test, or another compositor): nothing to reload
    try:
        subprocess.run(["mmsg", "dispatch", "reload_config"], capture_output=True, text=True, timeout=5)
    except (OSError, subprocess.TimeoutExpired):
        pass


def rei_lines():
    return (read(REI_CONFIG) or "").splitlines()


def ensure_source(main=None):
    """Put one `source` line for rei.toml at the end of [global] (or at the end of a .conf), so its values win."""
    main = main or main_config()
    if main is None:
        return False, "no config.conf or config.toml found in ~/.config/mango"
    is_toml = main.endswith(".toml")
    original = read(main) or ""
    lines = original.splitlines()
    pat = re.compile(r"^\s*source(?:_optional)?\s*=.*rei\.toml")
    want = 'source = "%s"' % REI_CONFIG if is_toml else "source=%s" % REI_CONFIG
    if is_toml:
        start, end = find_global_span(lines, True)
        if start is None:
            lines[0:0] = ["[global]", want, ""]
        else:
            lines = [l for i, l in enumerate(lines) if i not in range(start, end) or not pat.match(l)]
            start, end = find_global_span(lines, True)
            lines.insert(end, want)
    else:
        lines = [l for l in lines if not pat.match(l)]
        lines.append(want)
    text = "\n".join(lines) + "\n"
    if text == original:
        return True, ""
    fd, cand = tempfile.mkstemp(dir=os.path.dirname(main), prefix=".mangoconf-check-")
    os.close(fd)
    write_atomic(cand, text)
    ok, why = validate(cand, original, is_toml)
    if not ok:
        try:
            os.remove(cand)
        except OSError:
            pass
        return False, why
    os.replace(cand, main)
    return True, ""


def save_rei(get_lines):
    """Apply get_lines to rei.toml, validate it, install it, make sure the main config sources it, then reload."""
    main = main_config()
    if main is None:
        set_status("error: no config.conf or config.toml found in ~/.config/mango")
        print("error: no MangoWC config found in ~/.config/mango")
        return False
    original = read(REI_CONFIG) or ""
    lines = get_lines(original.splitlines())
    text = "\n".join(lines)
    if text and not text.endswith("\n"):
        text += "\n"
    fd, cand = tempfile.mkstemp(dir=CONFIG_DIR, prefix=".mangoconf-check-")
    os.close(fd)
    write_atomic(cand, text or "[global]\n")
    ok, why = validate(cand, original, True)
    if ok:
        os.replace(cand, REI_CONFIG)
    else:
        try:
            os.remove(cand)
        except OSError:
            pass
    if ok:
        ok, why = ensure_source(main)
    if not ok:
        set_status("error: " + why)
        print("error: " + why)
        return False
    set_status("ok")
    reload_mango()
    return True


def parse_value(key, raw):
    spec = KEYS[key]
    kind = spec[0]
    if kind == "monitorScale":
        return max(spec[1], min(spec[2], int(float(raw)))) / 100.0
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
            if spec[0] == "monitorScale":
                lines = set_rule_scale(lines, current_monitor()[0], value)
            elif spec[0] == "anim":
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

    return 0 if save_rei(lambda lines: apply(lines, True)) else 1


def cmd_reset(keys):
    for k in keys:
        if k not in KEYS and k != "cursor_theme":
            print("error: unknown option " + k)
            return 1

    def apply(lines):
        for key in keys:
            if key == "cursor_theme":
                # cursor is rei.toml's source of truth: keep an explicit default instead of dropping the key
                lines = set_key(lines, "cursor_theme", json.dumps(DEFAULTS.get("cursor_theme", "Adwaita")), True)
                continue
            spec = KEYS[key]
            if spec[0] == "monitorScale":
                lines = set_rule_scale(lines, current_monitor()[0], None)
                continue
            mkeys = ANIM_KEYS + ("animations",) if spec[0] == "anim" else spec[-1]
            for mk in mkeys:
                # cursor is rei.toml's source of truth: keep an explicit default instead of dropping the key
                if mk == "cursor_size":
                    lines = set_key(lines, mk, render_value(mk, DEFAULTS.get(mk, 24), True), True)
                else:
                    lines = reset_key(lines, mk, True)
        return lines

    return 0 if save_rei(apply) else 1


def set_raw_globals(pairs):
    """Set raw Mango [global] keys in rei.toml: (key, TOML value) pairs. Used by the cursor/theme settings."""
    def apply(lines):
        for key, rendered in pairs:
            lines = set_key(lines, key, rendered, True)
        return lines
    return save_rei(apply)


def import_globals(path):
    """Merge the [global] table of a Mango config into rei.toml (imported values win)."""
    if not os.path.isfile(path):
        set_status("error: the file to import was not found")
        return False
    glob = file_globals(path)
    if not glob:
        set_status("error: no [global] settings in the imported file")
        return False
    glob.pop("source", None)
    glob.pop("source_optional", None)
    pairs = []
    for k, v in glob.items():
        if isinstance(v, str):
            rendered = json.dumps(v)
        elif isinstance(v, bool):
            rendered = "1" if v else "0"
        elif isinstance(v, list):
            rendered = "[" + ", ".join(json.dumps(x) if isinstance(x, str) else str(x) for x in v) + "]"
        elif MANGO_TYPES.get(k) == "color" and isinstance(v, int):
            rendered = "0x%08x" % (v & 0xFFFFFFFF)
        else:
            rendered = str(v)
        pairs.append((k, rendered))
    return set_raw_globals(pairs)


def toml_value(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, (int, float)):
        return repr(v)
    if isinstance(v, str):
        return json.dumps(v)
    if isinstance(v, list):
        return "[" + ", ".join(toml_value(x) for x in v) + "]"
    raise TypeError(type(v).__name__)


def toml_key(key):
    key = str(key)
    return key if re.fullmatch(r"[A-Za-z0-9_-]+", key) else json.dumps(key)


def dump_table(rows, name=""):
    """TOML text of one table: its values, then its sub-tables (lists of tables as [[name]])."""
    out = []
    scalars = [(k, v) for k, v in rows.items() if not isinstance(v, dict) and not (isinstance(v, list) and v and all(isinstance(x, dict) for x in v))]
    for k, v in scalars:
        out.append("%s = %s" % (toml_key(k), toml_value(v)))
    for k, v in rows.items():
        sub = "%s.%s" % (name, toml_key(k)) if name else toml_key(k)
        if isinstance(v, dict):
            direct = any(not isinstance(x, dict) and not (isinstance(x, list) and x and all(isinstance(y, dict) for y in x)) for x in v.values())
            if not v or direct:
                if out:
                    out.append("")
                out.append("[%s]" % sub)
            out.extend(dump_table(v, sub))
        elif isinstance(v, list) and v and all(isinstance(x, dict) for x in v):
            for item in v:
                if out:
                    out.append("")
                out.append("[[%s]]" % sub)
                out.extend(dump_table(item, sub))
    return out


def merge_tables(base, extra):
    for k, v in extra.items():
        if isinstance(v, dict) and isinstance(base.get(k), dict):
            merge_tables(base[k], v)
        elif isinstance(v, list) and isinstance(base.get(k), list) and all(isinstance(x, dict) for x in v + base[k]):
            seen = {json.dumps(x, sort_keys=True) for x in base[k]}
            base[k] = base[k] + [x for x in v if json.dumps(x, sort_keys=True) not in seen]
        else:
            base[k] = v
    return base


def merged_config_text():
    """The main config with rei.toml applied, and our source lines gone: a standalone config.toml."""
    main = main_config()
    main_text = read(main) if main else ""
    if main_text is None:
        main_text = ""
    lines = [l for l in main_text.splitlines() if not re.match(r"^\s*source(?:_optional)?\s*=.*rei\.toml", l)]
    cleaned = "\n".join(lines) + "\n"
    rei_text = read(REI_CONFIG) or ""
    if tomllib is not None and (main is None or main.endswith(".toml")):
        try:
            base = tomllib.loads(cleaned) if cleaned.strip() else {}
            extra = tomllib.loads(rei_text) if rei_text.strip() else {}
            return "\n".join(dump_table(merge_tables(base, extra))).rstrip() + "\n"
        except ValueError:
            pass
    # A config MangoWC accepts but strict TOML does not: merge the [global] lines by hand.
    out = lines
    start, end = find_global_span(out, main is None or main.endswith(".toml"))
    if start is None:
        start = end = len(out)
    rei_lines = (rei_text.splitlines() if rei_text else [])
    rstart, rend = find_global_span(rei_lines, True)
    if rstart is not None:
        for rl in rei_lines[rstart:rend]:
            m = re.match(r"^\s*([A-Za-z0-9_.-]+)\s*=", rl)
            if not m:
                continue
            pat = re.compile(r"^\s*" + re.escape(m.group(1)) + r"\s*=")
            out = [l for l in out if not pat.match(l)]
            out.insert(end, rl)
            end += 1
    return "\n".join(out).rstrip() + "\n"


def cmd_export(path):
    if not path:
        path = os.path.join(HOME, "config.toml")
    text = merged_config_text()
    try:
        write_atomic(path, text)
    except OSError as e:
        set_status("error: could not write %s: %s" % (path, e))
        print("error: could not write %s" % path)
        return 1
    ok, why = validate(path, "", True)
    if not ok:
        try:
            os.remove(path)
        except OSError:
            pass
        set_status("error: " + why)
        print("error: " + why)
        return 1
    set_status("ok")
    print(path)
    return 0


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    a, rest = argv[0], argv[1:]
    if a == "--dump":
        glob = effective_globals()
        for k in rest:
            if k in KEYS:
                print("%s=%s" % (k, dump_value(k, glob)))
    elif a == "--set":
        return cmd_set(rest)
    elif a == "--reset":
        return cmd_reset(rest)
    elif a == "--import":
        if not rest:
            print("error: --import needs a file")
            return 2
        return 0 if import_globals(rest[0]) else 1
    elif a == "--export":
        return cmd_export(rest[0] if rest else "")
    elif a == "--status":
        print((read(STATUS) or "ok").strip())
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
