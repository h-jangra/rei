#!/usr/bin/env python3
"""Starts the apps of Tools > Autostart, one after another, when the session starts.

  autostart.py            start every enabled app of ~/.local/share/rei/autostart.tsv, in order
  autostart.py --list     print what would start (enabled, workspace, name, command), starts nothing

Each app is started in turn, a moment (1.5s) after the previous one, so the windows do not all open on top of each other. The workspace
column only reaches --list: a window opens where the compositor puts it (launching into MangoWC's named scratchpad would need the
app_id and title of a window that does not exist yet, so nothing is launched hidden here).
The shell runs this once per login (a marker in XDG_RUNTIME_DIR), not each time it restarts. The log is ~/.local/state/rei/autostart.log.
"""
import os
import subprocess
import sys
import time

HOME = os.path.expanduser("~")
DATA = os.environ.get("XDG_DATA_HOME") or HOME + "/.local/share"
STATE = os.environ.get("XDG_STATE_HOME") or HOME + "/.local/state"
TABLE = DATA + "/rei/autostart.tsv"
LOG = STATE + "/rei/autostart.log"
MAX_WS = 20  # two monitors, ten workspaces each


def log(msg: str) -> None:
    try:
        os.makedirs(os.path.dirname(LOG), exist_ok=True)
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(time.strftime("%H:%M:%S ") + msg + "\n")
    except OSError:
        pass


def load() -> list[dict]:
    apps = []
    try:
        with open(TABLE, encoding="utf-8") as f:
            for line in f:
                line = line.rstrip("\n")
                if not line or line.startswith("#"):
                    continue
                p = line.split("\t")
                if len(p) < 5 or not p[4].strip():
                    continue
                try:
                    ws = min(MAX_WS, int(p[1]))
                except ValueError:
                    ws = 0
                apps.append({"on": p[0] != "0", "ws": ws, "name": p[2], "cmd": p[4]})
    except OSError:
        pass
    return apps


def start(app: dict) -> None:
    subprocess.Popen(["sh", "-c", app["cmd"]], start_new_session=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main() -> int:
    apps = [a for a in load() if a["on"]]
    if "--list" in sys.argv:
        for a in apps:
            print("%s\t%d\t%s\t%s" % ("1", a["ws"], a["name"], a["cmd"]))
        return 0
    log("starting %d app(s)" % len(apps))
    for a in apps:
        try:
            start(a)
        except (OSError, subprocess.SubprocessError) as e:
            log("%s: could not start (%s)" % (a["name"], e))
            continue
        log("%s: started" % a["name"])
        time.sleep(1.5)
    log("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
