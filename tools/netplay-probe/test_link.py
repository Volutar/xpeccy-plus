#!/usr/bin/env python3
"""Netplay's link end to end on this machine: a lobby under workerd, a relay
(libjuice's TURN server in netplay-probe), hosts and guests as separate processes.

    python test_link.py --workerd <workerd> --probe <netplay-probe>

The probe needs Xpeccy+'s DLLs beside it on Windows (put it in a dist folder).
"""

import argparse
import os
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER_DIR = os.path.join(HERE, "..", "netplay-server")
PORT = 18788
TURN_PORT = 3479
probe = ""
server = "http://127.0.0.1:%d" % PORT
failures = []


def check(cond, what):
    print(("  ok    " if cond else "  FAIL  ") + what)
    if not cond:
        failures.append(what)


class Proc:
    """A probe run, its lines gathered as they come."""

    def __init__(self, *args):
        self.lines = []
        self.q = queue.Queue()
        self.p = subprocess.Popen([probe] + list(args), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            line = line.rstrip("\n")
            self.lines.append(line)
            self.q.put(line)
        self.q.put(None)

    def expect(self, prefix, timeout=30):
        end = time.time() + timeout
        for line in self.lines:
            if line.startswith(prefix):
                return line
        while time.time() < end:
            try:
                line = self.q.get(timeout=max(0.05, end - time.time()))
            except queue.Empty:
                break
            if line is None:
                break
            if line.startswith(prefix):
                return line
        return None

    def wait(self, timeout=60):
        try:
            return self.p.wait(timeout)
        except subprocess.TimeoutExpired:
            self.p.kill()
            return None

    def has(self, text):
        return any(text in line for line in self.lines)


def host(*args):
    h = Proc("host", "--server", server, *args)
    line = h.expect("session:", 20)
    return h, (line.split()[1] if line else "")


def join(sid, *args):
    return Proc("join", "--server", server, "--session", sid, *args)


def stop(h):
    if h.p.poll() is None:
        h.p.kill()
    h.wait(5)


def test_direct():
    print("direct, 1 MB there and back")
    h, sid = host("--seconds", "30")
    check(bool(sid), "the host announced a session")
    lst = Proc("list", "--server", server)
    lst.wait(20)
    check(any(sid in line for line in lst.lines), "the session is in the list")
    g = join(sid, "--name", "alice")
    rc = g.wait(60)
    check(g.expect("path:", 1) == "path: direct", "the path is direct")
    t = g.expect("transfer:", 1) or ""
    check(rc == 0 and "equal" in t, "the echo is the same bytes: " + t)
    check(h.expect("peers: 1 alice/direct", 5) is not None, "the host sees alice, direct")
    check(h.expect("note: alice left", 10) is not None, "and sees her leave")
    stop(h)


def test_loss():
    print("5% of the guest's packets lost")
    h, sid = host("--seconds", "40")
    g = join(sid, "--loss", "5")
    rc = g.wait(60)
    t = g.expect("transfer:", 1) or ""
    check(rc == 0 and "equal" in t, "the echo is the same bytes: " + t)
    stop(h)


def test_relay():
    print("relay only on the host")
    h = Proc("host", "--server", server, "--relay-only", "--seconds", "30", "--verbose")
    line = h.expect("session:", 20)
    sid = line.split()[1] if line else ""
    g = join(sid, "--name", "bob")
    rc = g.wait(60)
    check(g.expect("path:", 1) == "path: relay", "the path is the relay")
    t = g.expect("transfer:", 1) or ""
    check(rc == 0 and "equal" in t, "the echo is the same bytes: " + t)
    stop(h)
    # the host's description, as logged: relay candidates only
    desc = []
    on = False
    for line in h.lines:
        if "description:" in line:
            on = True
            continue
        if on:
            if line.startswith("a=candidate:"):
                desc.append(line)
            elif not line.startswith("a=") and not line.startswith("v=") and not line.startswith("m=") and not line.startswith("c=") and line.strip():
                on = False
    check(desc and all(" typ relay" in d for d in desc), "the host handed out relay addresses only (%d)" % len(desc))


def test_password():
    print("passwords")
    h, sid = host("--password", "right", "--seconds", "40")
    g = join(sid, "--password", "wrong", "--seconds", "30")
    g.wait(40)
    e = g.expect("ended:", 1) or ""
    check("password does not match" in e, "the wrong one is refused: " + e)
    g = join(sid, "--password", "right")
    rc = g.wait(60)
    check(rc == 0 and "equal" in (g.expect("transfer:", 1) or ""), "the right one gets in")
    stop(h)


def test_many():
    print("three guests, one leaves early")
    h, sid = host("--seconds", "40")
    a = join(sid, "--name", "ann", "--hold", "8", "--transfer", "20000")
    b = join(sid, "--name", "ben", "--hold", "8", "--transfer", "20000")
    c = join(sid, "--name", "cid", "--hold", "1", "--transfer", "20000")
    check(h.expect("peers: 3", 30) is not None, "the host has all three")
    c.wait(40)
    check(h.expect("note: cid left", 10) is not None, "cid leaves")
    for g, n in ((a, "ann"), (b, "ben")):
        rc = g.wait(40)
        if "-v" in sys.argv:
            for line in g.lines:
                print("    " + line)
        # halfway through its stay: cid has gone, the other is still there
        peers = [line[4:] for line in g.lines if line.startswith("mid-peer:")]
        host_ping = [line for line in peers if line.startswith("peer: 0 ")]
        check(rc == 0 and host_ping and " ping -1" not in host_ping[0], n + " still linked after cid left: " + (host_ping[0] if host_ping else "?"))
        others = [line for line in peers if not line.startswith("peer: 0 ")]
        check(len(others) == 1, n + " sees the one other guest: " + ", ".join(others))
    stop(h)


def test_leave():
    print("leaving and closing")
    t0 = time.time()
    h, sid = host("--seconds", "6")
    g = join(sid, "--hold", "1")
    g.wait(40)
    rc = h.wait(30)
    took = time.time() - t0
    left = h.expect("left", 1)
    check(rc == 0 and left is not None and took < 9, "the host leaves at its end and exits at once (%.1f s of 6)" % took)
    lst = Proc("list", "--server", server)
    lst.wait(20)
    check(not any(sid in line for line in lst.lines), "its session is off the list")
    # a guest whose host vanishes without a word
    h, sid = host("--seconds", "60")
    g = join(sid, "--hold", "30")
    g.expect("transfer:", 30)
    h.p.kill()
    t2 = time.time()
    g.wait(40)
    e = g.expect("ended:", 1) or ""
    check("lost" in e and time.time() - t2 < 15, "the guest sees the host lost within 15 s: " + e)


def main():
    global probe
    ap = argparse.ArgumentParser()
    ap.add_argument("--workerd", required=True)
    ap.add_argument("--probe", required=True)
    ap.add_argument("--only")
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()
    probe = a.probe
    tmp = tempfile.mkdtemp(prefix="link-")
    os.mkdir(os.path.join(tmp, "data"))
    for f in ("worker.js", "workerd.capnp"):
        shutil.copy(os.path.join(SERVER_DIR, f), tmp)
    env = dict(os.environ)
    env.update({
        "NETPLAY_TURN_MODE": "static", "NETPLAY_TURN_USER": "probe", "NETPLAY_TURN_PASS": "probe",
        "NETPLAY_TURN_URLS": "turn:127.0.0.1:%d?transport=udp" % TURN_PORT,
        "NETPLAY_POLL_SECONDS": "5", "NETPLAY_SESSIONS_PER_IP_HOUR": "1000",
    })
    lobby = subprocess.Popen([a.workerd, "serve", "workerd.capnp", "--socket-addr", "http=127.0.0.1:%d" % PORT,
                              "--directory-path", "data=" + os.path.join(tmp, "data")],
                             cwd=tmp, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    turn = Proc("turnserver", "--port", str(TURN_PORT), "--user", "probe", "--pass", "probe")
    try:
        if not turn.expect("turn:", 10):
            print("the TURN server did not start")
            return 1
        time.sleep(1)
        tests = [test_direct, test_loss, test_relay, test_password, test_many, test_leave]
        for t in tests:
            if not a.only or a.only in t.__name__:
                t()
    finally:
        stop(turn)
        lobby.terminate()
        lobby.wait()
        shutil.rmtree(tmp, ignore_errors=True)
    print("%d failed" % len(failures) if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
