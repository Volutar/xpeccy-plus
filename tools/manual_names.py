"""The tables of docs/manual/console-commands.md: python tools/manual.py names

Starts the program as for a picture (manual_shots.py), asks it for the Console's names, and
writes them between the page's marks.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import manual_shots

GROUPS = {
    "video": "Picture", "time": "Time", "window": "Windows", "osd": "Signs over the picture",
    "watches": "Watches",
    "shot": "Screenshots", "rec": "Video recording", "sound": "Sound", "tape": "Tapes",
    "disk": "Disks", "media": "Disk and tape files", "library": "Online Library", "slideshow": "Slide show", "cheats": "Cheats", "folder": "Folders used as disks", "saves": "Saves",
    "input": "Keyboard, mouse and gamepads", "keywin": "Virtual keyboard",
    "debugger": "Debugger", "app": "Application", "netplay": "Netplay", "log": "Event log",
}
# lists that depend on the computer, or are long
VALUES = {
    "video.palette": "a palette, or `default`", "video.shader": "a shader, or `none`",
    "video.shader.preset": "a preset of the shader, or `none`", "video.bezel": "a bezel, or `none`",
    "window.style": "a style, or `system`", "input.keymap": "a layout, or `machine`",
    "keywin.skin": "a skin", "app.start.machine": "a machine's name, as `machine` lists them",
}


def values(row):
    if row[1] in VALUES:
        return VALUES[row[1]]
    if row[2] == "yesno":
        return "yes, no"
    if not row[4]:
        return "text"
    if " to " in row[4]:
        return row[4].replace(" to ", "-")
    return ", ".join("`%s`" % v for v in row[4].split(" | "))


def table(head, rows):
    return "\n".join(["| " + " | ".join(head) + " |", "|" + "---|" * len(head)]
        + ["| " + " | ".join(c.replace("|", "\\|") for c in r) + " |" for r in rows]) + "\n"


def ask():
    exe = manual_shots.find_exe()
    with tempfile.TemporaryDirectory() as tmp:
        cfg = Path(tmp) / "config"
        shutil.copytree(exe.parent / "config", cfg)
        manual_shots.write_config(cfg, {})
        num = manual_shots.free_port()
        cmd = [exe, "--confdir", cfg, "--no-log", "--control-port", num]
        if os.name == "nt":
            pid, handle = manual_shots.start_hidden(cmd, exe.parent)
        else:
            pid, handle = subprocess.Popen([str(c) for c in cmd], cwd=exe.parent), None
        try:
            return [line.split("\t") for line in manual_shots.Port(num).run("list-names").splitlines()]
        finally:
            manual_shots.stop(pid, handle)


def main(src):
    rows = ask()
    commands = {r[1] for r in rows if r[0] == "command"}
    text = {
        "commands": table(["Command", "What it does"],
            [["`%s`" % " ".join(filter(None, (r[1], r[2]))), r[8]] for r in rows if r[0] == "command"]),
        "actions": table(["Name", "What it does"],
            [["`%s`" % r[1], r[8]] for r in rows if (r[0] == "action") and (r[1] not in commands)]),
        "settings": "",
    }
    marks = {"guest": "host", "local": "this computer"}
    for group, title in GROUPS.items():
        own = [r for r in rows if (r[0] == "setting") and (r[1].split(".")[0] == group)]
        limits = [", ".join(marks[f] for f in r[6].split(",") if f) for r in own]
        head = ["Name", "Values", "What it is"] + (["Only"] if any(limits) else [])
        lines = [["`%s`" % r[1], values(r), r[8], only][:len(head)] for r, only in zip(own, limits)]
        text["settings"] += "### %s\n\n%s\n" % (title, table(head, lines))
    path = src / "console-commands.md"
    page = path.read_text(encoding="utf-8")
    for name, body in text.items():
        page = re.sub(r"(<!-- %s -->\n).*?(<!-- end -->)" % name, lambda m: m[1] + "\n" + body.rstrip() + "\n\n" + m[2],
            page, count=1, flags=re.S)
    path.write_text(page, encoding="utf-8", newline="\n")
    missing = {r[1].split(".")[0] for r in rows if r[0] == "setting"} - set(GROUPS)
    if missing:
        sys.exit("no title for: " + ", ".join(sorted(missing)))
