"""A stand-in netplay lobby for the manual's pictures: python netplay_lobby.py PORT

Answers just enough of docs/netplay-protocol.md for the Join window to list three
sessions and for a host to be asked about one guest. Nothing connects through it.
"""

import hashlib
import json
import re
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def app_tag():
    """' n<NP_PROTO>.<core>' as a build of this tree sends it, its core hashed as
    cmake/genversion.cmake does: so the sessions are this build's, not grey"""
    proto = re.search(r"#define\s+NP_PROTO\s+(\d+)", (ROOT / "src/xcore/npwire.h").read_text()).group(1)
    files = [f for ext in ("c", "h", "cpp", "hpp", "ipp") for f in (ROOT / "src/libxpeccy").rglob("*." + ext)]
    files += [ROOT / "src/xcore" / n for n in ("npsync.cpp", "npsync.h", "machines.cpp")]
    for pat in ("tapetrap.*", "fastload.*", "sysnext*.*", "esp*.*"):
        files += (ROOT / "src/xcore").glob(pat)
    sums = ""
    for rel in sorted(f.relative_to(ROOT).as_posix() for f in files):
        data = (ROOT / rel).read_bytes().replace(b"\r", b"")
        sums += f"{rel} {hashlib.sha256(data).hexdigest()}\n"
    return f" n{proto}.{hashlib.sha256(sums.encode()).hexdigest()[:6]}"


APP = "Xpeccy+ 2026.12" + app_tag()

SESSIONS = [
    {"id": "k7xa2mq9fd", "name": "Manic Miner night", "host": "Alice", "machine": "ZX Spectrum 48K",
     "app": APP, "players": 1, "maxPlayers": 9, "password": False},
    {"id": "p3ne8wrt5b", "name": "Chaos tournament", "host": "Dmytro", "machine": "ZX Spectrum 128K",
     "app": APP, "players": 5, "maxPlayers": 9, "password": True},
    # a build from before the netplay number: grey in the list
    {"id": "c9vu4hs2ke", "name": "Head over Heels", "host": "Marta", "machine": "Pentagon 128K",
     "app": "Xpeccy+ 2026.10", "players": 2, "maxPlayers": 9, "password": False},
]


class Lobby(BaseHTTPRequestHandler):
    def reply(self, body, code=200):
        data = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/v1":
            self.reply({"server": "xpeccy-netplay", "protocol": 1, "poll": 5, "relay": False})
        elif self.path == "/v1/sessions":
            self.reply({"sessions": SESSIONS})
        elif "/wait?after=0" in self.path:
            self.reply({"events": [{"seq": 1, "type": "join", "join": "b2qm7xk4np", "name": "Bob",
                                    "app": APP, "desc": "a=ice-ufrag:x\r\n"}]})
        elif "/wait" in self.path:
            time.sleep(5)
            self.reply({"events": []})
        else:
            self.reply({"error": "not-found"}, 404)

    def do_POST(self):
        self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.path == "/v1/sessions":
            self.reply({"id": "k7xa2mq9fd", "token": "0" * 32, "ice": {"stun": [], "turn": []}, "poll": 5}, 201)
        else:
            self.reply({})

    def do_PATCH(self):
        self.rfile.read(int(self.headers.get("Content-Length", 0)))
        self.reply({})

    def do_DELETE(self):
        self.reply({})


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), Lobby).serve_forever()
