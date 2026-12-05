#!/usr/bin/env python3
"""The lobby's protocol test (docs/netplay-protocol.md).

Locally, it starts workerd with short timings and a coturn-style relay secret:
    python test_lobby.py --workerd <path to workerd>
Against a deployed lobby it runs the checks that leave nothing behind and need
no short timings:
    python test_lobby.py --server https://lobby.example.org
"""

import argparse
import base64
import hashlib
import hmac
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
SECRET = "test-secret"
POLL = 2
TURN_PER_DAY = 48

server = ""
ip_counter = [0]


def fresh_ip():
    # each check comes from an address of its own, so the limits do not mix
    ip_counter[0] += 1
    return "192.0.2.%d" % ip_counter[0]


def call(method, path, body=None, token=None, ip=None, raw=None):
    data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
    req = urllib.request.Request(server + path, data=data, method=method)
    req.add_header("User-Agent", "Xpeccy+/test")
    if data is not None:
        req.add_header("Content-Type", "application/json")
    if token:
        req.add_header("Authorization", "Bearer " + token)
    if ip:
        req.add_header("X-Test-IP", ip)
    try:
        with urllib.request.urlopen(req, timeout=POLL * 3 + 30) as r:
            return r.status, json.loads(r.read() or b"{}")
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")


failures = []


def check(cond, what):
    print(("  ok    " if cond else "  FAIL  ") + what)
    if not cond:
        failures.append(what)


def host(ip=None, **kw):
    body = {"name": "Test", "host": "Alice", "machine": "ZX128", "app": "Xpeccy+ test", "maxPlayers": 4}
    body.update(kw)
    st, r = call("POST", "/v1/sessions", body, ip=ip or fresh_ip())
    assert st == 201, (st, r)
    return r


def guest(sid, ip=None, name="Bob"):
    st, r = call("POST", "/v1/sessions/%s/join" % sid, {"name": name, "app": "Xpeccy+ test"}, ip=ip or fresh_ip())
    if st == 201:
        st2, r2 = call("POST", "/v1/joins/" + r["join"], {"desc": "v=0 guest"}, token=r["token"])
        assert st2 == 200, (st2, r2)
    return st, r


def leave(s):
    call("DELETE", "/v1/sessions/" + s["id"], token=s["token"])


def test_basics():
    print("basics")
    st, r = call("GET", "/v1")
    check(st == 200 and r.get("server") == "xpeccy-netplay" and r.get("protocol") == 1, "info")
    s = host()
    check(len(s["id"]) == 10 and len(s["token"]) == 32, "a session has an id and a token")
    check(any(u.startswith("stun:") for u in s["ice"]["stun"]), "STUN list handed out")
    st, r = call("GET", "/v1/sessions", ip=fresh_ip())
    mine = [x for x in r.get("sessions", []) if x["id"] == s["id"]]
    check(st == 200 and len(mine) == 1 and mine[0]["host"] == "Alice" and "token" not in mine[0], "listed, no token")
    call("PATCH", "/v1/sessions/" + s["id"], {"open": False}, token=s["token"])
    st, r = call("GET", "/v1/sessions", ip=fresh_ip())
    check(not [x for x in r["sessions"] if x["id"] == s["id"]], "a closed session is not listed")
    st, r = guest(s["id"])
    check(st == 403 and r.get("error") == "closed", "a closed session refuses guests")
    call("PATCH", "/v1/sessions/" + s["id"], {"open": True, "players": 4}, token=s["token"])
    st, r = guest(s["id"])
    check(st == 403 and r.get("error") == "full", "a full session refuses guests")
    s9 = host(maxPlayers=9, players=8)
    st, r = call("GET", "/v1/sessions", ip=fresh_ip())
    nine = [x for x in r.get("sessions", []) if x["id"] == s9["id"]]
    check(nine and nine[0]["maxPlayers"] == 9, "nine in a session: the host and eight guests")
    st, r = guest(s9["id"])
    check(st != 403, "the eighth guest may knock")
    call("PATCH", "/v1/sessions/" + s9["id"], {"open": False}, token=s9["token"])
    call("PATCH", "/v1/sessions/" + s["id"], {"open": False, "players": 1}, token=s["token"])
    st, r = call("PATCH", "/v1/sessions/" + s["id"], {"open": True}, token="0" * 32)
    check(st == 401, "a wrong token is refused")
    st, r = call("POST", "/v1/sessions", raw=b"{nope", ip=fresh_ip())
    check(st == 400, "not JSON: 400")
    st, r = guest("nosuchid00")
    check(st == 404 and r.get("error") == "gone", "a session that does not exist is gone")
    leave(s)
    # the host's half of the password check goes to every join after it is set
    s = host()
    st, r = guest(s["id"])
    check(st == 201 and "knock" not in r, "no knock before the host sets one")
    call("PATCH", "/v1/sessions/" + s["id"], {"knock": "zz"}, token=s["token"])
    st, r = guest(s["id"])
    check(st == 201 and "knock" not in r, "a knock that is not 70 hex digits is not kept")
    knock = "01" + "02" + "00" + "ab" * 32
    call("PATCH", "/v1/sessions/" + s["id"], {"knock": knock}, token=s["token"])
    st, r = guest(s["id"])
    check(st == 201 and r.get("knock") == knock, "the knock handed to a join")
    leave(s)


def test_accept_refuse():
    print("accept and refuse")
    s = host()
    st, g = guest(s["id"])
    check(st == 201 and g.get("join") and g.get("token"), "join request taken")
    st, r = call("POST", "/v1/joins/" + g["join"], {"desc": "again"}, token=g["token"])
    check(st == 409, "the description goes once")
    call("POST", "/v1/sessions/%s/join" % s["id"], {"name": "Half"}, ip=fresh_ip())
    st, r = call("GET", "/v1/sessions/%s/wait?after=0" % s["id"], token=s["token"])
    ev = r.get("events", [])
    check(len(ev) == 1 and ev[0]["type"] == "join" and ev[0]["name"] == "Bob" and ev[0]["desc"] == "v=0 guest",
          "the host gets the request with its description, not one still without")
    seq = ev[0]["seq"] if ev else 0
    # the guest waits; the host answers while it does
    got = {}

    def poll():
        got["r"] = call("GET", "/v1/joins/" + g["join"], token=g["token"])

    th = threading.Thread(target=poll)
    th.start()
    time.sleep(0.5)
    t0 = time.time()
    call("POST", "/v1/sessions/%s/answer" % s["id"], {"join": g["join"], "accept": True, "desc": "v=0 host"}, token=s["token"])
    th.join()
    st, r = got["r"]
    check(st == 200 and r == {"state": "accepted", "desc": "v=0 host"}, "the guest's long poll wakes with the answer")
    check(time.time() - t0 < 1.5, "at once, not at the poll's end")
    st, r = call("GET", "/v1/sessions/%s/wait?after=%d" % (s["id"], seq), token=s["token"])
    check(st == 200 and r.get("events") == [], "nothing new: the wait ends empty after the poll time")
    st, r = call("GET", "/v1/sessions/%s/wait?after=0" % s["id"], token=s["token"])
    check(len(r.get("events", [])) == 1, "an event seen before comes again for after=0 (a lost reply)")
    st, g2 = guest(s["id"], name="Eve")
    call("POST", "/v1/sessions/%s/answer" % s["id"], {"join": g2["join"], "accept": False, "reason": "full"}, token=s["token"])
    st, r = call("GET", "/v1/joins/" + g2["join"], token=g2["token"])
    check(r == {"state": "refused", "reason": "full"}, "refused with the host's reason")
    st, r = call("POST", "/v1/sessions/%s/answer" % s["id"], {"join": g2["join"], "accept": True, "desc": "v=0 late"}, token=s["token"])
    check(st == 409 and r.get("error") == "done", "an answer to a settled request: 409")
    st, r = call("POST", "/v1/turn", token=g["token"])
    check(st == 200 and "ice" in r, "an accepted guest may ask for relay credentials")
    st, r = call("POST", "/v1/turn", token=g2["token"])
    check(st == 401, "a refused one may not")
    leave(s)


def test_cancel_and_leave():
    print("cancel and leave")
    s = host()
    st, g = guest(s["id"])
    call("DELETE", "/v1/joins/" + g["join"], token=g["token"])
    st, r = call("GET", "/v1/sessions/%s/wait?after=0" % s["id"], token=s["token"])
    types = [e["type"] for e in r.get("events", [])]
    check(types == ["join", "cancel"], "the host sees the guest give up")
    st, g = guest(s["id"])
    got = {}

    def poll():
        got["r"] = call("GET", "/v1/joins/" + g["join"], token=g["token"])

    th = threading.Thread(target=poll)
    th.start()
    time.sleep(0.5)
    leave(s)
    th.join()
    check(got["r"][1] == {"state": "refused", "reason": "gone"}, "a waiting guest hears the host left")
    st, r = guest(s["id"])
    check(st == 404, "the session is gone")


def test_busy():
    print("guests waiting")
    s = host()
    bare = [call("POST", "/v1/sessions/%s/join" % s["id"], {"name": "Bare"}, ip=fresh_ip())[0] for _ in range(8)]
    codes = [guest(s["id"])[0] for _ in range(9)]
    check(bare == [201] * 8 and codes[:8] == [201] * 8, "joins with no description do not count")
    check(codes[8] == 429, "the ninth waiting guest is turned away")
    leave(s)
    # joins taken while there was room, described once it is gone
    s = host()
    late = [call("POST", "/v1/sessions/%s/join" % s["id"], {"name": "Late"}, ip=fresh_ip())[1] for _ in range(2)]
    codes = [guest(s["id"])[0] for _ in range(7)]
    st1, r1 = call("POST", "/v1/joins/" + late[0]["join"], {"desc": "v=0 late"}, token=late[0]["token"])
    st2, r2 = call("POST", "/v1/joins/" + late[1]["join"], {"desc": "v=0 late"}, token=late[1]["token"])
    check(codes == [201] * 7 and st1 == 200 and st2 == 429 and r2.get("error") == "busy",
          "the cap holds when the description comes")
    st, r = call("GET", "/v1/joins/" + late[1]["join"], token=late[1]["token"])
    check(r == {"state": "refused", "reason": "busy"}, "and that request is refused, busy")
    leave(s)


def test_timeouts():
    print("timeouts (short timings)")
    s = host()
    st, bare = call("POST", "/v1/sessions/%s/join" % s["id"], {"name": "Bare"}, ip=fresh_ip())
    st, g = guest(s["id"])
    time.sleep(2.2)
    call("GET", "/v1/sessions", ip=fresh_ip())		# the sweep runs on a request
    st, r = call("GET", "/v1/joins/" + bare["join"], token=bare["token"])
    check(r == {"state": "refused", "reason": "late"}, "a join with no description goes first, late")
    st, r = call("POST", "/v1/joins/" + bare["join"], {"desc": "v=0 too late"}, token=bare["token"])
    check(st == 409 and r.get("error") == "late", "its description is refused as late")
    time.sleep(1.8)
    call("GET", "/v1/sessions", ip=fresh_ip())
    st, r = call("GET", "/v1/joins/" + g["join"], token=g["token"])
    check(r == {"state": "refused", "reason": "timeout"}, "a host that does not answer refuses")
    st, r = call("GET", "/v1/sessions/%s/wait?after=0" % s["id"], token=s["token"])
    check([e["type"] for e in r.get("events", [])] == ["join", "cancel"], "and the host hears so")
    s2 = host()
    time.sleep(8)
    call("GET", "/v1/sessions", ip=fresh_ip())
    st, r = call("GET", "/v1/sessions", ip=fresh_ip())
    check(not [x for x in r["sessions"] if x["id"] == s2["id"]], "a silent host drops off the list")
    leave(s)


def test_limits():
    print("limits")
    ip = fresh_ip()
    codes = [call("POST", "/v1/sessions", {"name": "x"}, ip=ip)[0] for _ in range(4)]
    check(codes == [201, 201, 201, 429], "sessions per address per hour")
    # the day's cap (TURN_PER_DAY below) is reached within this many more
    for n in range(TURN_PER_DAY):
        r = host()
        if not r["ice"]["turn"]:
            break
    check(r["ice"].get("relay") == "limit" and r["ice"]["turn"] == [], "relay credentials past the day's cap: none, and why")


def test_coturn():
    print("relay credentials (coturn style)")
    s = host()
    t = s["ice"]["turn"]
    check(len(t) == 1 and t[0]["urls"] == ["turn:127.0.0.1:3478?transport=udp"], "the relay's address")
    user = t[0]["username"]
    expiry = int(user.split(":")[0])
    check(abs(expiry - time.time() - 43200) < 60 and user.endswith(":" + s["id"]), "user name: expiry and session")
    mac = base64.b64encode(hmac.new(SECRET.encode(), user.encode(), hashlib.sha1).digest()).decode()
    check(t[0]["credential"] == mac, "password = HMAC-SHA1 of the user name")
    leave(s)


def main():
    global server
    ap = argparse.ArgumentParser()
    ap.add_argument("--workerd", help="start this workerd with short timings")
    ap.add_argument("--server", help="test a running lobby")
    a = ap.parse_args()
    proc = None
    tmp = None
    if a.workerd:
        tmp = tempfile.mkdtemp(prefix="lobby-")
        os.mkdir(os.path.join(tmp, "data"))
        for f in ("worker.js", "workerd.capnp"):
            shutil.copy(os.path.join(HERE, f), tmp)
        env = dict(os.environ)
        env.update({
            "NETPLAY_TURN_MODE": "coturn", "NETPLAY_TURN_SECRET": SECRET,
            "NETPLAY_TURN_URLS": "turn:127.0.0.1:3478?transport=udp", "NETPLAY_IP_HEADER": "x-test-ip",
            "NETPLAY_POLL_SECONDS": str(POLL), "NETPLAY_SESSION_IDLE_SECONDS": "6",
            "NETPLAY_JOIN_TIMEOUT_SECONDS": "3", "NETPLAY_DESCRIBE_SECONDS": "2", "NETPLAY_SESSIONS_PER_IP_HOUR": "3",
            "NETPLAY_TURN_PER_DAY": str(TURN_PER_DAY),
        })
        port = 18787
        proc = subprocess.Popen([a.workerd, "serve", "workerd.capnp", "--socket-addr", "http=127.0.0.1:%d" % port,
                                 "--directory-path", "data=" + os.path.join(tmp, "data")],
                                cwd=tmp, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
        server = "http://127.0.0.1:%d" % port
        for _ in range(100):
            try:
                if call("GET", "/v1")[0] == 200:
                    break
            except OSError:
                time.sleep(0.1)
    elif a.server:
        server = a.server.rstrip("/")
    else:
        ap.error("--workerd or --server")
    try:
        test_basics()
        test_accept_refuse()
        test_cancel_and_leave()
        test_busy()
        if proc:
            test_coturn()
            test_timeouts()
            test_limits()
    finally:
        if proc:
            proc.terminate()
            proc.wait()
            shutil.rmtree(tmp, ignore_errors=True)
    print("%d failed" % len(failures) if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
