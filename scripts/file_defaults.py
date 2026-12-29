#!/usr/bin/env python3
"""The file associations Settings made from Files (Settings > System > File Defaults).

  file_defaults.py list             one line per association: MIME, current app, then app-id/name pairs, tab separated
  file_defaults.py set MIME APP     make APP the default for MIME (and keep it on the list)
  file_defaults.py reset            remove only these associations, never the core defaults (browser, mail, ...)

The list is ~/.local/share/rei/file-defaults.txt, written by Files when "Set as default" is used.
"""
import os
import subprocess
import sys

home = os.path.expanduser("~")
data = os.environ.get("XDG_DATA_HOME", f"{home}/.local/share")
config = os.environ.get("XDG_CONFIG_HOME", f"{home}/.config")
tracked = f"{data}/rei/file-defaults.txt"
mimeapps = f"{config}/mimeapps.list"


def read():
    try:
        with open(tracked) as f:
            return dict(line.rstrip("\n").split("\t", 1) for line in f if "\t" in line)
    except OSError:
        return {}


def write(items):
    os.makedirs(os.path.dirname(tracked), exist_ok=True)
    if items:
        with open(tracked, "w") as f:
            for mime, app in items.items():
                f.write(f"{mime}\t{app}\n")
    else:
        try:
            os.remove(tracked)
        except FileNotFoundError:
            pass


def default(mime):
    try:
        return subprocess.check_output(
            ["gio", "mime", mime], text=True, stderr=subprocess.DEVNULL
        ).split("Default application for", 1)[1].split(":", 1)[1].strip().split()[0]
    except (OSError, subprocess.SubprocessError, IndexError):
        return ""


def apps(mime):
    try:
        output = subprocess.check_output(
            ["gio", "mime", mime], text=True, stderr=subprocess.DEVNULL
        )
    except (OSError, subprocess.SubprocessError):
        return []

    result = []
    for line in output.splitlines():
        app = line.strip().split()[0] if line.startswith("    ") and line.strip() else ""
        if app.endswith(".desktop") and app not in result:
            result.append(app)
    return result


def name(app):
    dirs = [f"{data}/applications"] + [
        f"{p}/applications" for p in os.environ.get(
            "XDG_DATA_DIRS", "/usr/local/share:/usr/share"
        ).split(":") if p
    ]
    for directory in dirs:
        try:
            with open(f"{directory}/{app}", errors="replace") as f:
                for line in f:
                    if line.startswith("Name="):
                        return line[5:].strip()
        except OSError:
            pass
    return app.removesuffix(".desktop")


def main(args):
    items = read()

    if args == ["list"]:
        for mime, saved in items.items():
            current = default(mime) or saved
            entries = [mime, current]
            for app in apps(mime):
                entries.extend((app, name(app)))
            print("\t".join(entries))
        return 0

    if len(args) == 3 and args[0] == "set":
        mime, app = args[1:]
        try:
            subprocess.run(["gio", "mime", mime, app], check=True)
        except (OSError, subprocess.CalledProcessError):
            return 1
        items[mime] = app
        write(items)
        return 0

    if args == ["reset"]:
        try:
            with open(mimeapps) as f:
                lines = f.readlines()
        except OSError:
            lines = []

        output = []
        section = ""
        for line in lines:
            value = line.strip()
            if value.startswith("[") and value.endswith("]"):
                section = value[1:-1]
            if section == "Default Applications" and "=" in value:
                mime, apps_list = value.split("=", 1)
                if mime in items:
                    remaining = [a for a in apps_list.split(";") if a and a != items[mime]]
                    if not remaining:
                        continue
                    line = f"{mime}={';'.join(remaining)};\n"
            output.append(line)

        os.makedirs(os.path.dirname(mimeapps), exist_ok=True)
        with open(mimeapps, "w") as f:
            f.writelines(output)
        write({})
        return 0

    print("Usage: file_defaults.py list | set MIME APP | reset", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
