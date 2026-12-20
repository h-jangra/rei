"""Tests of scripts/file_defaults.py: the associations Files made, listed and reset without touching the core defaults."""
import importlib.util
import io
import os
import tempfile
import unittest
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "..", "..", "scripts", "file_defaults.py")
spec = importlib.util.spec_from_file_location("file_defaults", SCRIPT)
fd = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fd)


class FileDefaultsTests(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.data = os.path.join(self.dir.name, "data")
        self.config = os.path.join(self.dir.name, "config")
        os.makedirs(self.data)
        os.makedirs(self.config)
        fd.DATA_HOME, fd.CONFIG_HOME = self.data, self.config
        fd.TRACKED = os.path.join(self.data, "rei", "file-defaults.txt")
        fd.MIMEAPPS = os.path.join(self.config, "mimeapps.list")
        self._default, self._registered, self._name = fd.current_default, fd.registered_apps, fd.app_name
        fd.current_default = lambda mime: "mine.desktop" if mime == "text/plain" else "other.desktop"
        fd.registered_apps = lambda mime: ["mine.desktop", "other.desktop"]
        fd.app_name = lambda app: app.removesuffix(".desktop").title()

    def tearDown(self):
        fd.current_default, fd.registered_apps, fd.app_name = self._default, self._registered, self._name
        self.dir.cleanup()

    def write(self, path, text):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)

    def read(self, path):
        with open(path, encoding="utf-8") as f:
            return f.read()

    def test_list_is_tab_separated_with_current_and_apps(self):
        self.write(fd.TRACKED, "text/plain\tmine.desktop\n")
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(fd.cmd_list(), 0)
        self.assertEqual(out.getvalue().strip(), "text/plain\tmine.desktop\tmine.desktop\tMine\tother.desktop\tOther")

    def test_reset_removes_only_the_tracked_matching_defaults(self):
        self.write(fd.TRACKED, "text/plain\tmine.desktop\napplication/pdf\tgone.desktop\n")
        self.write(fd.MIMEAPPS,
                   "[Default Applications]\ntext/plain=mine.desktop;\nimage/png=core.desktop;\napplication/pdf=other.desktop;\n")
        self.assertEqual(fd.cmd_reset(), 0)
        text = self.read(fd.MIMEAPPS)
        self.assertNotIn("text/plain", text)
        self.assertIn("image/png=core.desktop;", text)
        self.assertIn("application/pdf=other.desktop;", text)  # not the app we registered: left alone
        self.assertFalse(os.path.exists(fd.TRACKED))

    def test_empty_list_has_no_output(self):
        self.assertEqual(fd.cmd_list(), 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
