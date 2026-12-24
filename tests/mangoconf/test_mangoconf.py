"""Tests of scripts/mangoconf.py and of the foot template of scripts/templates.py, in a temp XDG tree.

No MangoWC and no foot needed: `mango` is a stub on PATH (it prints "[ERROR]: stub refusal" when
MANGOCONF_STUB_FAIL=1, which is how mangoconf.py reads a refusal), and the foot themes are tiny fake files.
Run: python3 tests/mangoconf/test_mangoconf.py
"""
import atexit
import importlib.util
import json
import os
import shutil
import stat
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
TMP = tempfile.mkdtemp(prefix="mangoconf-test-")
atexit.register(shutil.rmtree, TMP, ignore_errors=True)

# The footprinted theme files live in a fake FOOT_THEMES; templates.py reads its env at import time.
THEMES = os.path.join(TMP, "foot-themes")
os.makedirs(THEMES)
for name, text in {
    "nord": "[colors-dark]\nbackground=2e3440\n",  # dark only, like the real nord theme
    "dracula": "[colors-dark]\nbackground=282a36\n[colors-light]\nbackground=fffbeb\n",
    "catppuccin-mocha": "[colors-dark]\nbackground=1e1e2e\n",
    "catppuccin-latte": "[colors-light]\nbackground=eff1f5\n",
}.items():
    with open(os.path.join(THEMES, name), "w", encoding="utf-8") as f:
        f.write(text)
os.environ["REI_FOOT_THEMES"] = THEMES
os.environ["REI_FOOT_CONF"] = os.path.join(TMP, "foot.ini")
os.environ["XDG_CONFIG_HOME"] = os.path.join(TMP, "config")
os.environ["XDG_STATE_HOME"] = os.path.join(TMP, "state")
os.environ.pop("MANGO_INSTANCE_SIGNATURE", None)


def load(name, *parts):
    spec = importlib.util.spec_from_file_location(name, os.path.join(ROOT, *parts))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


mc = load("mangoconf", "scripts", "mangoconf.py")
tpl = load("templates", "scripts", "templates.py")

BIN = os.path.join(TMP, "bin")
os.makedirs(BIN)
with open(os.path.join(BIN, "mango"), "w", encoding="utf-8") as f:
    f.write('#!/bin/sh\n[ "$MANGOCONF_STUB_FAIL" = 1 ] && echo "[ERROR]: stub refusal"\nexit 0\n')
os.chmod(os.path.join(BIN, "mango"), os.stat(os.path.join(BIN, "mango")).st_mode | stat.S_IXUSR)
with open(os.path.join(BIN, "mmsg"), "w", encoding="utf-8") as f:
    f.write('#!/bin/sh\n[ -n "$MANGOCONF_MMSG_LOG" ] && echo "$@" >> "$MANGOCONF_MMSG_LOG"\n'
            '[ "$1 $2" = "get all-monitors" ] && [ -n "$MANGOCONF_MMSG_MONITORS" ] && echo "$MANGOCONF_MMSG_MONITORS"\nexit 0\n')
os.chmod(os.path.join(BIN, "mmsg"), os.stat(os.path.join(BIN, "mmsg")).st_mode | stat.S_IXUSR)


class MangoConfCase(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(dir=TMP)
        self.cfgdir = os.path.join(self.dir, "mango")
        self.statedir = os.path.join(self.dir, "state", "rei")
        os.makedirs(self.cfgdir)
        mc.CONFIG_DIR, mc.STATE_DIR = self.cfgdir, self.statedir
        mc.REI_CONFIG = os.path.join(self.cfgdir, "rei.toml")
        mc.STATUS = os.path.join(self.statedir, "mango-status.txt")
        self._path = os.environ.get("PATH", "")
        os.environ["PATH"] = BIN + os.pathsep + self._path
        os.environ.pop("MANGOCONF_STUB_FAIL", None)

    def tearDown(self):
        os.environ["PATH"] = self._path
        shutil.rmtree(self.dir, ignore_errors=True)

    def write(self, name, text):
        with open(os.path.join(self.cfgdir, name), "w", encoding="utf-8") as f:
            f.write(text)

    def read(self, name):
        with open(os.path.join(self.cfgdir, name), encoding="utf-8") as f:
            return f.read()

def call_main(*args):
    import io
    from contextlib import redirect_stdout
    out = io.StringIO()
    with redirect_stdout(out):
        code = mc.main(list(args))
    return code, out.getvalue()


class PrecedenceTests(MangoConfCase):
    def test_rei_toml_wins_over_the_main_config(self):
        self.write("config.conf", "gap_inner_horizontal=3\ngap_inner_vertical=3\n")
        self.write("rei.toml", "[global]\ngap_inner_horizontal = 12\ngap_inner_vertical = 12\n")
        code, out = call_main("--dump", "gapsIn")
        self.assertEqual((code, out.strip()), (0, "gapsIn=12"))
        code, _ = call_main("--set", "cursorSize", "33")
        self.assertEqual(code, 0)
        self.assertIn("cursor_size = 33", self.read("rei.toml"))
        self.assertNotIn("cursor_size", self.read("config.conf"))

    def test_toml_used_when_no_conf(self):
        self.write("config.toml", "[global]\ngap_inner_horizontal = 7\ngap_inner_vertical = 7\n")
        code, out = call_main("--dump", "gapsIn")
        self.assertEqual((code, out.strip()), (0, "gapsIn=7"))


class DuplicateKeyTests(MangoConfCase):
    def test_main_duplicate_last_wins_and_set_goes_to_rei(self):
        self.write("config.toml", "[global]\ngap_inner_horizontal = 3\ngap_inner_horizontal = 9\n")
        code, out = call_main("--dump", "gapsIn")
        self.assertEqual(out.strip(), "gapsIn=9")  # not the default (5): tomllib refuses duplicates, MangoWC takes the last
        code, _ = call_main("--set", "gapsIn", "20")
        self.assertEqual(code, 0)
        self.assertIn("gap_inner_horizontal = 20", self.read("rei.toml"))
        self.assertEqual(self.read("config.toml").count("gap_inner_horizontal"), 2)


class SetResetImportExportTests(MangoConfCase):
    def test_set_reset_keeps_the_main_config(self):
        self.write("config.toml", "[global]\ncursor_size = 24\n")
        code, _ = call_main("--set", "cursorSize", "40")
        self.assertEqual(code, 0)
        self.assertIn("cursor_size = 40", self.read("rei.toml"))
        self.assertIn("source =", self.read("config.toml"))
        self.assertIn("cursor_size = 24", self.read("config.toml"))
        code, _ = call_main("--reset", "cursorSize")
        self.assertEqual(code, 0)
        self.assertIn("cursor_size = 24", self.read("rei.toml"))  # cursor stays explicit in rei.toml (source of truth)
        self.assertIn("cursor_size = 24", self.read("config.toml"))

    def test_refused_change_leaves_config_untouched(self):
        self.write("config.toml", "[global]\ncursor_size = 24\n")
        os.environ["MANGOCONF_STUB_FAIL"] = "1"
        code, out = call_main("--set", "cursorSize", "40")
        self.assertEqual(code, 1)
        self.assertIn("stub refusal", out)
        self.assertEqual(self.read("config.toml"), "[global]\ncursor_size = 24\n")
        self.assertFalse(os.path.exists(os.path.join(self.cfgdir, "rei.toml")))
        self.assertTrue(mc.read(mc.STATUS).startswith("error: "))

    def test_import_and_export(self):
        self.write("config.toml", "[global]\ncursor_size = 24\n\n[bind.default]\n\"SUPER+Return\" = \"spawn,foot\"\n")
        imported = os.path.join(self.dir, "import.toml")
        with open(imported, "w", encoding="utf-8") as f:
            f.write("[global]\ngap_inner_horizontal = 11\ngap_inner_vertical = 11\n")
        code, _ = call_main("--import", imported)
        self.assertEqual(code, 0)
        exported = os.path.join(self.dir, "export.toml")
        code, out = call_main("--export", exported)
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), exported)
        with open(exported, encoding="utf-8") as f:
            text = f.read()
        self.assertIn("gap_inner_horizontal = 11", text)
        self.assertIn("cursor_size = 24", text)
        self.assertIn("[bind.default]", text)
        self.assertNotIn("source", text)
        self.assertEqual(text.count("gap_inner_horizontal"), 1)

    def test_tag_num_sets_and_clamps_and_reloads(self):
        self.write("config.toml", "[global]\ntag_num = 8\n")
        code, out = call_main("--dump", "tag_num")
        self.assertEqual((code, out.strip()), (0, "tag_num=8"))
        log = os.path.join(self.dir, "mmsg.log")
        os.environ["MANGO_INSTANCE_SIGNATURE"] = "test"
        os.environ["MANGOCONF_MMSG_LOG"] = log
        try:
            code, _ = call_main("--set", "tag_num", "10")
            self.assertEqual(code, 0)
            self.assertIn("tag_num = 10", self.read("rei.toml"))
            with open(log, encoding="utf-8") as f:
                self.assertEqual(f.read().strip(), "dispatch reload_config")
            code, _ = call_main("--set", "tag_num", "99")
            self.assertEqual(code, 0)
            self.assertIn("tag_num = 31", self.read("rei.toml"))
            os.remove(os.path.join(self.cfgdir, "config.toml"))
            self.write("config.conf", "tag_num=8\n")
            code, _ = call_main("--set", "tag_num", "0")
            self.assertEqual(code, 0)
            self.assertIn("tag_num = 1", self.read("rei.toml"))
            self.assertIn("source=", self.read("config.conf"))
        finally:
            os.environ.pop("MANGO_INSTANCE_SIGNATURE", None)
            os.environ.pop("MANGOCONF_MMSG_LOG", None)


class MonitorScaleTests(MangoConfCase):
    MONITORS = json.dumps({"monitors": [
        {"name": "eDP-1", "scale": 1, "active": True},
        {"name": "HDMI-A-1", "scale": 2, "active": False},
    ]})

    def setUp(self):
        super().setUp()
        self.write("config.toml", "[global]\n")
        os.environ["MANGOCONF_MMSG_MONITORS"] = self.MONITORS

    def tearDown(self):
        os.environ.pop("MANGOCONF_MMSG_MONITORS", None)
        super().tearDown()

    def test_dump_reads_the_focused_monitor(self):
        code, out = call_main("--dump", "monitorScale")
        self.assertEqual((code, out.strip()), (0, "monitorScale=100"))

    def test_set_adds_a_rule_for_the_focused_monitor(self):
        code, _ = call_main("--set", "monitorScale", "150")
        self.assertEqual(code, 0)
        self.assertIn('monitor_rule = "name:^eDP-1$,scale:1.5"', self.read("rei.toml"))

    def test_set_keeps_the_other_rules_and_updates_only_ours(self):
        self.write("rei.toml", '[global]\nmonitor_rule = ["name:^HDMI-A-1$,width:2560,height:1440,refresh:144,scale:1", "name:^eDP-1$,scale:1"]\n')
        code, _ = call_main("--set", "monitorScale", "150")
        self.assertEqual(code, 0)
        self.assertIn('["name:^HDMI-A-1$,width:2560,height:1440,refresh:144,scale:1", "name:^eDP-1$,scale:1.5"]', self.read("rei.toml"))

    def test_reset_removes_the_scale_and_the_empty_rule(self):
        self.write("rei.toml", '[global]\nmonitor_rule = "name:^eDP-1$,scale:1.5"\n')
        code, _ = call_main("--reset", "monitorScale")
        self.assertEqual(code, 0)
        self.assertNotIn("monitor_rule", self.read("rei.toml"))


class FootThemeTests(unittest.TestCase):
    def test_dark_only_theme_has_no_light_file(self):
        self.assertEqual(tpl.foot_theme_file("nord", True), os.path.join(THEMES, "nord"))
        self.assertEqual(tpl.foot_theme_file("nord", False), "")
        self.assertEqual(tpl.foot_theme_file("onedark", False), "")

    def test_both_section_theme(self):
        self.assertEqual(tpl.foot_theme_file("dracula", False), os.path.join(THEMES, "dracula"))
        self.assertEqual(tpl.foot_theme_colors(os.path.join(THEMES, "dracula"), False)["background"], "fffbeb")

    def test_split_themes(self):
        self.assertEqual(tpl.foot_theme_file("catppuccin", True), os.path.join(THEMES, "catppuccin-mocha"))
        self.assertEqual(tpl.foot_theme_file("catppuccin", False), os.path.join(THEMES, "catppuccin-latte"))

    def test_unmapped_and_malicious_ids(self):
        self.assertEqual(tpl.foot_theme_file("everforest", True), "")
        self.assertEqual(tpl.foot_theme_file("../../../etc/passwd", True), "")
        self.assertEqual(tpl.foot_theme_file("a/b", True), "")

    def test_light_nord_leaves_foot_ini_alone(self):
        conf = os.path.join(TMP, "foot.ini")
        with open(conf, "w", encoding="utf-8") as f:
            f.write("[main]\nfont=Foo\n")
        tpl.FOOT_CONF = conf
        tpl.apply_foot({}, False, "nord")
        with open(conf, encoding="utf-8") as f:
            self.assertEqual(f.read(), "[main]\nfont=Foo\n")
        self.assertFalse(os.path.exists(conf + ".rei-backup"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
