"""Tests of scripts/niriconf.py, in a temp tree with a stub `niri` on PATH.

The stub validates like niri (it refuses when NIRICONF_STUB_FAIL=1 or the config file is missing) and answers `niri msg`.
Run: python3 tests/niriconf/test_niriconf.py
"""
import atexit
import importlib.util
import io
import os
import shutil
import stat
import tempfile
import unittest
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
TMP = tempfile.mkdtemp(prefix="niriconf-test-")
atexit.register(shutil.rmtree, TMP, ignore_errors=True)

spec = importlib.util.spec_from_file_location("niriconf", os.path.join(ROOT, "scripts", "niriconf.py"))
nc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(nc)

BIN = os.path.join(TMP, "bin")
os.makedirs(BIN)
with open(os.path.join(BIN, "niri"), "w", encoding="utf-8") as f:
    f.write('''#!/bin/sh
if [ "$1" = validate ]; then
    cfg=""
    while [ $# -gt 0 ]; do [ "$1" = -c ] && cfg="$2"; shift; done
    [ -f "$cfg" ] || { echo "  × no config at $cfg" >&2; exit 1; }
    [ "$NIRICONF_STUB_FAIL" = 1 ] && { echo "  × stub refusal" >&2; exit 1; }
    exit 0
fi
if [ "$1" = msg ]; then echo '[{"app_id":"foot"},{"app_id":"rei-settings"},{"app_id":"bad app/id"}]'; exit 0; fi
exit 0
''')
os.chmod(os.path.join(BIN, "niri"), os.stat(os.path.join(BIN, "niri")).st_mode | stat.S_IXUSR)


def call_main(*args):
    out = io.StringIO()
    with redirect_stdout(out):
        code = nc.main(list(args))
    return code, out.getvalue()


class NiriConfCase(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(dir=TMP)
        cfgdir = os.path.join(self.dir, "niri")
        os.makedirs(cfgdir)
        nc.NIRI_DIR = cfgdir
        nc.CONFIG = os.path.join(cfgdir, "config.kdl")
        nc.USER_FILE = os.path.join(cfgdir, "rei-user.kdl")
        nc.STATE_DIR = os.path.join(self.dir, "state", "rei")
        nc.BASELINE = os.path.join(nc.STATE_DIR, "niri-baseline")
        nc.STATUS = os.path.join(nc.STATE_DIR, "niri-status.txt")
        self.look = os.path.join(self.dir, "look.kdl")
        with open(self.look, "w", encoding="utf-8") as f:
            f.write("layout {\n    gaps 7\n}\n\nstruts {\n    left 2\n}\n")
        nc.LOOK_FILE = self.look
        self._path = os.environ.get("PATH", "")
        os.environ["PATH"] = BIN + os.pathsep + self._path
        os.environ.pop("NIRICONF_STUB_FAIL", None)

    def tearDown(self):
        os.environ["PATH"] = self._path
        shutil.rmtree(self.dir, ignore_errors=True)

    def write(self, path, text):
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)

    def read(self, path):
        with open(path, encoding="utf-8") as f:
            return f.read()

    def write_cfg(self, text):
        self.write(nc.CONFIG, text)


class EnsureIncludeTests(NiriConfCase):
    def test_include_added_once_with_backup(self):
        self.write_cfg("layout {\n}\n")
        code, _ = call_main("--ensure-include")
        self.assertEqual(code, 0)
        cfg = self.read(nc.CONFIG)
        self.assertTrue(cfg.rstrip().endswith('include "~/.config/niri/rei-user.kdl"'))
        self.assertEqual(cfg.count("rei-user.kdl"), 1)
        self.assertTrue(os.path.exists(nc.CONFIG + ".rei-backup6"))
        self.assertTrue(os.path.exists(nc.USER_FILE))
        code, _ = call_main("--ensure-include")
        self.assertEqual(code, 0)
        self.assertEqual(self.read(nc.CONFIG).count("rei-user.kdl"), 1)

    def test_no_config_is_an_error(self):
        code, out = call_main("--ensure-include")
        self.assertEqual(code, 1)
        self.assertIn("no config.kdl", out)

    def test_stub_refusal_puts_the_config_back(self):
        self.write_cfg("layout {\n}\n")
        os.environ["NIRICONF_STUB_FAIL"] = "1"
        code, out = call_main("--ensure-include")
        self.assertEqual(code, 1)
        self.assertIn("stub refusal", out)
        self.assertEqual(self.read(nc.CONFIG), "layout {\n}\n")


class SetDumpTests(NiriConfCase):
    def test_set_dump_reset(self):
        self.write_cfg("")
        self.assertEqual(call_main("--set", "gaps", "9")[0], 0)
        self.assertIn("gaps=9", call_main("--dump", "gaps")[1])
        self.assertIn("// state: ", self.read(nc.USER_FILE))
        self.assertEqual(call_main("--reset", "gaps")[0], 0)
        self.assertIn("gaps=7", call_main("--dump", "gaps")[1])  # the value of the look file

    def test_values_are_clamped_and_checked(self):
        self.write_cfg("")
        self.assertEqual(call_main("--set", "gaps", "999")[0], 0)
        self.assertIn("gaps=40", call_main("--dump", "gaps")[1])
        before = self.read(nc.USER_FILE)
        code, out = call_main("--set", "borderActive", "red")
        self.assertEqual(code, 1)
        self.assertIn("must be #rrggbb", out)
        self.assertEqual(self.read(nc.USER_FILE), before)

    def test_refused_by_niri_keeps_the_old_file(self):
        self.write_cfg("")
        self.assertEqual(call_main("--set", "gaps", "3")[0], 0)
        before = self.read(nc.USER_FILE)
        os.environ["NIRICONF_STUB_FAIL"] = "1"
        code, out = call_main("--set", "gaps", "4")
        self.assertEqual(code, 1)
        self.assertIn("stub refusal", out)
        self.assertEqual(self.read(nc.USER_FILE), before)
        self.assertTrue(self.read(nc.STATUS).startswith("error: "))


class RuleTests(NiriConfCase):
    def test_rule_add_set_get_remove(self):
        self.write_cfg("")
        self.assertEqual(call_main("--rule-add", "foot")[0], 0)
        self.assertEqual(call_main("--rule-set", "foot", "float", "1")[0], 0)
        code, out = call_main("--rule-get", "foot")
        self.assertEqual(code, 0)
        self.assertIn("float=1", out)
        self.assertIn("foot", call_main("--rules")[1])
        self.assertEqual(call_main("--rule-remove", "foot")[0], 0)
        self.assertEqual(call_main("--rule-get", "foot")[0], 1)

    def test_app_id_is_checked(self):
        self.write_cfg("")
        code, out = call_main("--rule-add", "bad app; rm")
        self.assertEqual(code, 1)
        self.assertIn("app id", out)

    def test_windows_lists_app_ids(self):
        code, out = call_main("--windows")
        self.assertEqual(code, 0)
        self.assertEqual(out.split(), ["foot"])  # the shell's own windows and a bad id are skipped


class RestoreTests(NiriConfCase):
    def test_restore_puts_the_file_back(self):
        self.write_cfg("")
        original = '// state: {"rules":{},"values":{"gaps":3}}\n'
        self.write(nc.USER_FILE, original)
        self.assertEqual(call_main("--set", "gaps", "5")[0], 0)
        self.assertTrue(os.path.isdir(nc.BASELINE))
        self.assertEqual(call_main("--restore")[0], 0)
        self.assertEqual(self.read(nc.USER_FILE), original)
        self.assertFalse(os.path.isdir(nc.BASELINE))


if __name__ == "__main__":
    unittest.main(verbosity=2)
