"""A netplay session for the manual's pictures: python netplay_group.py PORT

A lobby on this machine (workerd from build/netplay/workerd, as tools/netplay-server runs
it) and three guests of the program that join the first session listed there: Bob plays,
Chris navigates, Dana observes. The guests run on the shots' hidden desktop with no sound,
and go when this script is stopped: a job object closes them with it.
"""

import ctypes
import json
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
import manual_shots  # noqa: E402

GUESTS = [("Bob", "player"), ("Chris", "navigator"), ("Dana", "observer")]
PREFIX = "xpeccy-manual-netplay-"	# and the port: a run on another port is another's


def job():
    # every process put in it ends when the last handle to it does: this script's
    class Basic(ctypes.Structure):
        _fields_ = [("user", ctypes.c_int64), ("job_user", ctypes.c_int64), ("flags", wintypes.DWORD),
            ("min_ws", ctypes.c_size_t), ("max_ws", ctypes.c_size_t), ("procs", wintypes.DWORD),
            ("affinity", ctypes.c_size_t), ("prio", wintypes.DWORD), ("sched", wintypes.DWORD)]

    class Ext(ctypes.Structure):
        _fields_ = [("basic", Basic), ("io", ctypes.c_uint64 * 6), ("proc_mem", ctypes.c_size_t),
            ("job_mem", ctypes.c_size_t), ("peak_proc", ctypes.c_size_t), ("peak_job", ctypes.c_size_t)]

    k = ctypes.windll.kernel32
    k.CreateJobObjectW.restype = wintypes.HANDLE
    h = k.CreateJobObjectW(None, None)
    info = Ext()
    info.basic.flags = 0x2000		# JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    k.SetInformationJobObject(h, 9, ctypes.byref(info), ctypes.sizeof(info))
    return h


def put(jb, handle):
    ctypes.windll.kernel32.AssignProcessToJobObject(wintypes.HANDLE(jb), wintypes.HANDLE(int(handle)))


def sessions(url):
    try:
        with urllib.request.urlopen(url + "/v1/sessions", timeout=2) as r:
            return json.load(r).get("sessions", [])
    except OSError:
        return []


def main(port):
    exe = manual_shots.find_exe()
    # what the last run on this port left (it is stopped, never ends on its own); one still
    # running would hold the port, and the shot would not start
    for old in Path(tempfile.gettempdir()).glob(f"{PREFIX}{port}-*"):
        shutil.rmtree(old, ignore_errors=True)
    tmp = Path(tempfile.mkdtemp(prefix=f"{PREFIX}{port}-"))
    jb = job()
    lobby = tmp / "lobby"
    (lobby / "data").mkdir(parents=True)
    for f in ("worker.js", "workerd.capnp"):
        shutil.copy(ROOT / "tools" / "netplay-server" / f, lobby)
    wd = subprocess.Popen([str(ROOT / "build" / "netplay" / "workerd" / "workerd.exe"), "serve", "workerd.capnp",
        "--socket-addr", f"http=127.0.0.1:{port}", "--directory-path", f"data={lobby / 'data'}"],
        cwd=lobby, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    put(jb, wd._handle)
    url = f"http://127.0.0.1:{port}"
    while not sessions(url):		# the shot's program hosts
        time.sleep(0.5)
    for i, (name, role) in enumerate(GUESTS):
        cfg = tmp / f"guest{i}"
        shutil.copytree(exe.parent / "config", cfg)
        manual_shots.write_config(cfg, {"GENERAL": {"netplay.server": url}})
        _, handle = manual_shots.start_hidden([exe, "--confdir", cfg, "--no-log", "--join",
            "--player-name", name, "--role", role], exe.parent)
        put(jb, handle)
        time.sleep(4)			# one at a time: the host lets each in
    while True:
        time.sleep(60)


if __name__ == "__main__":
    main(int(sys.argv[1]))
