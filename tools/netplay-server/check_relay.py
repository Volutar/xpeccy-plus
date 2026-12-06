#!/usr/bin/env python3
"""Checks a running lobby's relay end to end: the lobby hands out a credential,
and the relay (coturn, or Cloudflare's) takes it and lends an address. Python 3,
nothing to install.

    python check_relay.py https://example.org/netplay
    python check_relay.py http://127.0.0.1:8787 --turn-host 127.0.0.1

A session is made for it, unlisted, and removed at the end.
"""

import argparse
import hashlib
import hmac
import json
import os
import socket
import struct
import sys
import urllib.error
import urllib.request

MAGIC = 0x2112A442
ALLOCATE = 0x0003
A_USERNAME, A_MI, A_ERROR, A_REALM, A_NONCE = 0x0006, 0x0008, 0x0009, 0x0014, 0x0015
A_XOR_RELAYED, A_XOR_MAPPED, A_TRANSPORT, A_LIFETIME = 0x0016, 0x0020, 0x0019, 0x000D


def call(server, method, path, body=None, token=None):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(server + path, data=data, method=method)
    req.add_header("User-Agent", "Xpeccy+/check")
    if data is not None:
        req.add_header("Content-Type", "application/json")
    if token:
        req.add_header("Authorization", "Bearer " + token)
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return r.status, json.loads(r.read() or b"{}")
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")


def attr(kind, value):
    pad = (4 - len(value) % 4) % 4
    return struct.pack("!HH", kind, len(value)) + value + b"\0" * pad


def message(kind, tid, attrs, key=None):
    body = b"".join(attr(k, v) for k, v in attrs)
    if key is not None:
        # MESSAGE-INTEGRITY over the header with the length up to and including it
        head = struct.pack("!HHI", kind, len(body) + 24, MAGIC) + tid
        mac = hmac.new(key, head + body, hashlib.sha1).digest()
        body += attr(A_MI, mac)
    return struct.pack("!HHI", kind, len(body), MAGIC) + tid + body


def parse(data):
    kind, length, magic = struct.unpack("!HHI", data[:8])
    tid = data[8:20]
    attrs = {}
    pos = 20
    while pos + 4 <= 20 + length:
        k, n = struct.unpack("!HH", data[pos:pos + 4])
        attrs.setdefault(k, data[pos + 4:pos + 4 + n])
        pos += 4 + n + (4 - n % 4) % 4
    return kind, tid, attrs


def xor_address(v):
    family, port = v[1], struct.unpack("!H", v[2:4])[0] ^ (MAGIC >> 16)
    if family == 1:
        ip = struct.unpack("!I", v[4:8])[0] ^ MAGIC
        return "%s:%d" % (socket.inet_ntoa(struct.pack("!I", ip)), port)
    return "IPv6 port %d" % port


def allocate(host, port, user, password):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(3)
    addr = (socket.gethostbyname(host), port)

    def ask(msg):
        for _ in range(3):
            s.sendto(msg, addr)
            try:
                return parse(s.recv(2048))
            except socket.timeout:
                pass
        raise SystemExit("no answer from the relay at %s:%d (UDP blocked?)" % addr)

    tid = os.urandom(12)
    kind, _, a = ask(message(ALLOCATE, tid, [(A_TRANSPORT, bytes([17, 0, 0, 0]))]))
    if kind != 0x0113 or A_NONCE not in a:
        raise SystemExit("the relay did not ask for a credential (answer 0x%04x)" % kind)
    realm, nonce = a[A_REALM], a[A_NONCE]
    key = hashlib.md5(user.encode() + b":" + realm + b":" + password.encode()).digest()
    tid = os.urandom(12)
    kind, _, a = ask(message(ALLOCATE, tid, [
        (A_TRANSPORT, bytes([17, 0, 0, 0])), (A_USERNAME, user.encode()), (A_REALM, realm), (A_NONCE, nonce)], key))
    if kind != 0x0103:
        err = a.get(A_ERROR, b"\0\0\0\0")
        code = err[2] * 100 + err[3]
        raise SystemExit("the relay refused the credential: %d %s" % (code, err[4:].decode(errors="replace")))
    print("relay address  %s" % xor_address(a[A_XOR_RELAYED]))
    if A_XOR_MAPPED in a:
        print("seen from      %s" % xor_address(a[A_XOR_MAPPED]))
    # give it back at once: a refresh with lifetime 0
    tid = os.urandom(12)
    s.sendto(message(0x0004, tid, [
        (A_LIFETIME, struct.pack("!I", 0)), (A_USERNAME, user.encode()), (A_REALM, realm), (A_NONCE, nonce)], key), addr)
    s.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("server", help="the lobby's address, as Xpeccy+ takes it")
    ap.add_argument("--turn-host", help="reach the relay at this address instead of the one the lobby names")
    a = ap.parse_args()
    server = a.server.rstrip("/")
    st, info = call(server, "GET", "/v1")
    print("lobby          %s" % json.dumps(info))
    if st != 200:
        return 1
    st, s = call(server, "POST", "/v1/sessions", {
        "name": "relay check", "host": "check", "machine": "-", "app": "Xpeccy+ check",
        "maxPlayers": 2, "open": False})
    if st != 201:
        print("the lobby made no session: %d %s" % (st, s))
        return 1
    try:
        ice = s["ice"]
        print("stun           %s" % ", ".join(ice.get("stun", [])))
        if not ice.get("turn"):
            print("no relay: %s" % ice.get("relay", "the lobby offers none"))
            return 1
        t = ice["turn"][0]
        urls = t["urls"] if isinstance(t["urls"], list) else [t["urls"]]
        udp = [u for u in urls if u.startswith("turn:") and "transport=tcp" not in u]
        if not udp:
            print("no UDP relay among %s" % urls)
            return 1
        hostport = udp[0][5:].split("?")[0]
        host, _, port = hostport.rpartition(":") if hostport.count(":") == 1 else (hostport, "", "3478")
        print("relay          %s" % udp[0])
        allocate(a.turn_host or host, int(port or 3478), t["username"], t["credential"])
        print("ok")
        return 0
    finally:
        call(server, "DELETE", "/v1/sessions/" + s["id"], token=s["token"])


if __name__ == "__main__":
    sys.exit(main())
