#!/usr/bin/env python3
"""The file associations Settings made from Files (Settings > System > File Defaults).

  file_defaults.py list             one line per association: MIME, current app, then app-id/name pairs, tab separated
  file_defaults.py set MIME APP     make APP the default for MIME (and keep it on the list)
  file_defaults.py reset            remove only these associations, never the core defaults (browser, mail, ...)

The list is ~/.local/share/rei/file-defaults.txt, written by Files when "Set as default" is used.
"""
import glob
import os
import subprocess
import sys

HOME = os.path.expanduser("~")
DATA_HOME = os.environ.get("XDG_DATA_HOME", os.path.join(HOME, ".local", "share"))
CONFIG_HOME = os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config"))
TRACKED = os.path.join(DATA_HOME, "rei", "file-defaults.txt")
MIMEAPPS = os.path.join(CONFIG_HOME, "mimeapps.list")
APP_DIRS = [os.path.join(d, "applications") for d in
            [DATA_HOME] + [p for p in os.environ.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share").split(":") if p]]


def read_tracked():
    try:
        with open(TRACKED, encoding="utf-8") as fh:
            return [tuple(line.rstrip("\n").split("\t", 1)) for line in fh if "\t" in line]
    except OSError:
        return []


def write_tracked(items):
    os.makedirs(os.path.dirname(TRACKED), exist_ok=True)
    seen, lines = set(), []
    for mime, app in items:
        if not mime or not app or mime in seen:
            continue
        seen.add(mime)
        lines.append(f"{mime}\t{app}")
    if lines:
        with open(TRACKED, "w", encoding="utf-8") as fh:
            fh.write("\n".join(lines) + "\n")
    else:
        try:
            os.remove(TRACKED)
        except OSError:
            pass


def current_default(mime):
    try:
        out = subprocess.run(["xdg-mime", "query", "default", mime], capture_output=True, text=True, timeout=5).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        out = ""
    if out:
        return out
    entries = mimeapps_defaults()
    return entries.get(mime, "")


def mimeapps_defaults():
    out = {}
    try:
        with open(MIMEAPPS, encoding="utf-8") as fh:
            section = ""
            for line in fh:
                line = line.strip()
                if line.startswith("[") and line.endswith("]"):
                    section = line[1:-1]
                elif section == "Default Applications" and "=" in line:
                    mime, apps = line.split("=", 1)
                    for app in apps.split(";"):
                        if app:
                            out[mime.strip()] = app.strip()
    except OSError:
        pass
    return out


def app_name(app_id):
    for directory in APP_DIRS:
        path = os.path.join(directory, app_id)
        if not os.path.isfile(path):
            continue
        try:
            with open(path, encoding="utf-8", errors="replace") as fh:
                for line in fh:
                    if line.startswith("Name="):
                        return line[5:].strip().replace("\t", " ")
        except OSError:
            pass
    return app_id.removesuffix(".desktop")


def registered_apps(mime):
    ids = []
    try:
        out = subprocess.run(["gio", "mime", mime], capture_output=True, text=True, timeout=5).stdout
        section = ""
        for line in out.splitlines():
            if line.rstrip().endswith(":"):
                section = line.strip().lower()
            elif section and line.startswith("    "):
                app = line.strip().split()[0]
                if app.endswith(".desktop") and app not in ids:
                    ids.append(app)
    except (OSError, subprocess.SubprocessError):
        pass
    if not ids:  # no gio: the desktop entries that advertise this type
        for directory in APP_DIRS:
            for path in glob.glob(os.path.join(directory, "*.desktop")):
                try:
                    with open(path, encoding="utf-8", errors="replace") as fh:
                        text = fh.read()
                except OSError:
                    continue
                if ("MimeType=" in text and mime in text) or current_default(mime) == os.path.basename(path):
                    ids.append(os.path.basename(path))
    current = current_default(mime)
    if current and current not in ids:
        ids.insert(0, current)
    return ids


def cmd_list():
    for mime, app in read_tracked():
        fields = [mime, current_default(mime) or app]
        for app_id in registered_apps(mime):
            fields += [app_id, app_name(app_id)]
        print("\t".join(fields))
    return 0


def cmd_set(mime, app):
    if not mime or not app:
        return 2
    try:
        subprocess.run(["gio", "mime", mime, app], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        pass
    items = [(m, app if m == mime else a) for m, a in read_tracked()]
    if mime not in {m for m, _ in items}:
        items.append((mime, app))
    write_tracked(items)
    return 0


def cmd_reset():
    tracked = read_tracked()
    if not tracked:
        return 0
    wanted = dict(tracked)
    try:
        with open(MIMEAPPS, encoding="utf-8") as fh:
            lines = fh.readlines()
    except OSError:
        lines = []
    out, section = [], ""
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            section = stripped[1:-1]
        if section == "Default Applications" and "=" in stripped:
            mime, apps = stripped.split("=", 1)
            mime = mime.strip()
            keep = [a for a in apps.split(";") if a and not (wanted.get(mime) == a)]
            if mime in wanted and not keep:
                continue
            if mime in wanted:
                line = f"{mime}={';'.join(keep)};\n"
        out.append(line)
    try:
        with open(MIMEAPPS, "w", encoding="utf-8") as fh:
            fh.writelines(out)
    except OSError:
        pass
    write_tracked([])
    return 0


def main(argv):
    if argv[:1] == ["list"]:
        return cmd_list()
    if len(argv) == 3 and argv[0] == "set":
        return cmd_set(argv[1], argv[2])
    if argv[:1] == ["reset"]:
        return cmd_reset()
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
