"""Tests of scripts/hyprconf.py, in a temp tree with a stub `hyprctl` on PATH.

Covers what the script does to the user's files: the overrides file (set, replace, reset),
the baseline and restore, the animation presets, the monitors file and the hypridle editor.
Run: python3 tests/hyprconf/test_hyprconf.py
"""
import atexit
import importlib.util
import io
import json
import os
import shutil
import stat
import tempfile
import unittest
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
TMP = tempfile.mkdtemp(prefix="hyprconf-test-")
atexit.register(shutil.rmtree, TMP, ignore_errors=True)

spec = importlib.util.spec_from_file_location("hyprconf", os.path.join(ROOT, "scripts", "hyprconf.py"))
hc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hc)

MONITORS_JSON = [{"name": "DP-1", "width": 2560, "height": 1440, "refreshRate": 144.0, "x": 0, "y": 0, "scale": 1.0,
                  "transform": 0, "disabled": False, "description": "Dell",
                  "availableModes": ["2560x1440@144.00Hz", "1920x1080@60.00Hz"]}]
BIN = os.path.join(TMP, "bin")
os.makedirs(BIN)
with open(os.path.join(BIN, "hyprctl"), "w", encoding="utf-8") as f:
    f.write('''#!/bin/sh
if [ "$1" = getoption ]; then
    case "$2" in
        decoration:blur:size) echo '{"option":"decoration:blur:size","int":8}' ;;
        general:gaps_in) echo '{"option":"general:gaps_in","css":"5 5 5 5"}' ;;
        decoration:blur:enabled) echo '{"option":"decoration:blur:enabled","bool":true}' ;;
        *) exit 1 ;;
    esac
    exit 0
fi
if [ "$1" = monitors ]; then
    echo '%s'
    exit 0
fi
exit 0
''' % json.dumps(MONITORS_JSON).replace("'", "'\\''"))
os.chmod(os.path.join(BIN, "hyprctl"), os.stat(os.path.join(BIN, "hyprctl")).st_mode | stat.S_IXUSR)


def call_capture(fn, *args):
    out = io.StringIO()
    with redirect_stdout(out):
        code = fn(*args)
    return code, out.getvalue()


class HyprConfCase(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(dir=TMP)
        hc.OVERRIDES = os.path.join(self.dir, "hypr", "shellOverrides", "main.lua")
        hc.ANIMATIONS = os.path.join(self.dir, "hypr", "shellOverrides", "animations.lua")
        hc.MONITORS = os.path.join(self.dir, "hypr", "monitors.lua")
        hc.HYPRIDLE = os.path.join(self.dir, "hypr", "hypridle.conf")
        hc.BASELINE = os.path.join(self.dir, "state", "hypr-baseline")
        os.makedirs(os.path.dirname(hc.OVERRIDES))
        self._path = os.environ.get("PATH", "")
        os.environ["PATH"] = BIN + os.pathsep + self._path

    def tearDown(self):
        os.environ["PATH"] = self._path
        shutil.rmtree(self.dir, ignore_errors=True)

    def write(self, path, text):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)

    def read(self, path):
        with open(path, encoding="utf-8") as f:
            return f.read()


class OverridesTests(HyprConfCase):
    def test_set_replaces_and_resets_one_line(self):
        self.write(hc.OVERRIDES, "-- mine\n")
        hc.edit([("decoration:blur:enabled", "1")], [])
        text = self.read(hc.OVERRIDES)
        self.assertIn("-- mine\n", text)
        self.assertEqual(text.count("hl.config("), 1)
        self.assertIn("hl.config({ decoration = { blur = { enabled = true } } })", text)

        hc.edit([("decoration:blur:enabled", "0")], [])
        text = self.read(hc.OVERRIDES)
        self.assertEqual(text.count("hl.config("), 1)  # replaced, not added twice
        self.assertIn("enabled = false", text)

        hc.edit([("decoration:blur:size", "4")], [])
        self.assertEqual(self.read(hc.OVERRIDES).count("hl.config("), 2)

        hc.edit([], ["decoration:blur:enabled"])
        text = self.read(hc.OVERRIDES)
        self.assertEqual(text.count("hl.config("), 1)
        self.assertIn("size = 4", text)
        self.assertNotIn("enabled", text)

    def test_values_are_typed(self):
        self.assertEqual(hc.lua_value("general:border_size", "2"), "2")
        self.assertEqual(hc.lua_value("general:border_size", "2.5"), "2.5")
        self.assertEqual(hc.lua_value("general:border_size", 'a"b'), '"a\\"b"')
        self.assertEqual(hc.lua_value("animations:enabled", "0"), "false")
        self.assertEqual(hc.lua_value("animations:enabled", "1"), "true")

    def test_baseline_and_restore(self):
        self.write(hc.OVERRIDES, "old = 1\n")
        hc.edit([("general:gaps_in", "5")], [])
        self.assertIn("old = 1\n", self.read(os.path.join(hc.BASELINE, "main.lua")))
        self.assertTrue(os.path.exists(os.path.join(hc.BASELINE, "animations.lua.absent")))
        hc.restore()
        self.assertEqual(self.read(hc.OVERRIDES), "old = 1\n")

    def test_dump_reads_hyprctl(self):
        code, out = call_capture(hc.dump, ["decoration:blur:size", "general:gaps_in", "decoration:blur:enabled", "nope"])
        self.assertIn("decoration:blur:size=8", out)
        self.assertIn("general:gaps_in=5", out)  # css: the first number
        self.assertIn("decoration:blur:enabled=1", out)  # bool as 0/1
        self.assertNotIn("nope=", out)


class PresetTests(HyprConfCase):
    def test_preset_writes_the_animation_file(self):
        hc.preset("fast")
        self.assertIn("pc_wobble", self.read(hc.ANIMATIONS))
        self.assertIn("animations = { enabled = true }", self.read(hc.OVERRIDES))
        hc.preset("off")
        self.assertEqual(self.read(hc.ANIMATIONS), "")
        self.assertIn("animations = { enabled = false }", self.read(hc.OVERRIDES))


class MonitorTests(HyprConfCase):
    def test_write_and_read_round_trip(self):
        hc.mon_write({"DP-1": {"output": "DP-1", "mode": "2560x1440@144.00Hz", "position": "0x0", "scale": "1.25",
                               "disabled": "false", "cm": "srgb"}})
        text = self.read(hc.MONITORS)
        self.assertIn('output = "DP-1"', text)
        self.assertIn("disabled = false", text)
        mons = hc.mon_read()
        self.assertEqual(mons["DP-1"]["scale"], "1.25")
        self.assertEqual(mons["DP-1"]["cm"], "srgb")

    def test_quotes_in_a_value_are_escaped(self):
        hc.mon_write({"eDP-1": {"output": 'e"dp', "position": "0x0"}})
        self.assertEqual(hc.mon_read()["e\"dp"]["position"], "0x0")

    def test_set_keeps_the_other_fields_and_never_disables_the_only_screen(self):
        hc.monitor_set("DP-1", [("scale", "1.5")])
        mons = hc.mon_read()
        self.assertEqual(mons["DP-1"]["scale"], "1.5")
        self.assertEqual(mons["DP-1"]["mode"], "2560x1440@144.00Hz")  # from the live monitor
        hc.monitor_set("DP-1", [("disabled", "1")])
        self.assertNotEqual(hc.mon_read()["DP-1"].get("disabled"), "true")

    def test_unknown_monitor_changes_nothing(self):
        hc.monitor_set("HDMI-9", [("scale", "2")])
        self.assertFalse(os.path.exists(hc.MONITORS))


class IdleTests(HyprConfCase):
    def setUp(self):
        super().setUp()
        self.write(hc.HYPRIDLE, "general {\n    lock_cmd = pidof rei-lock || rei-lock\n}\n\n"
                                "listener {\n    timeout = 300\n    on-timeout = loginctl lock-session\n}\n\n"
                                "listener {\n    timeout = 360\n    on-timeout = hyprctl dispatch dpms off\n"
                                "    on-resume = hyprctl dispatch dpms on\n}\n")

    def get(self):
        _, out = call_capture(hc.idle_get, hc.HYPRIDLE)
        return dict(line.split("=") for line in out.split())

    def test_get_reads_the_listeners(self):
        self.assertEqual(self.get(), {"lock": "300", "screenOff": "360", "suspend": "0"})

    def test_set_changes_and_removes(self):
        hc.idle_set(hc.HYPRIDLE, "lock", 120)
        self.assertEqual(self.get()["lock"], "120")
        self.assertIn("on-timeout = loginctl lock-session", self.read(hc.HYPRIDLE))  # the command stays
        hc.idle_set(hc.HYPRIDLE, "lock", 0)
        self.assertEqual(self.get()["lock"], "0")
        self.assertNotIn("lock-session", self.read(hc.HYPRIDLE))

    def test_set_adds_a_missing_listener(self):
        hc.idle_set(hc.HYPRIDLE, "suspend", 600)
        self.assertEqual(self.get()["suspend"], "600")
        self.assertIn("on-timeout = systemctl suspend || loginctl suspend", self.read(hc.HYPRIDLE))


if __name__ == "__main__":
    unittest.main(verbosity=2)
