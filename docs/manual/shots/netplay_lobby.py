"""A stand-in netplay lobby for the manual's pictures: python netplay_lobby.py PORT

Answers just enough of docs/netplay-protocol.md for the Join window to list three
sessions and for a host to be asked about one guest. Nothing connects through it.
"""

import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

SESSIONS = [
    {"id": "k7xa2mq9fd", "name": "Manic Miner night", "host": "Alice", "machine": "ZX Spectrum 48K",
     "app": "Xpeccy+ 2026.12", "players": 1, "maxPlayers": 9, "password": False},
    {"id": "p3ne8wrt5b", "name": "Chaos tournament", "host": "Dmitry", "machine": "ZX Spectrum 128K",
     "app": "Xpeccy+ 2026.12", "players": 5, "maxPlayers": 9, "password": True},
    {"id": "c9vu4hs2ke", "name": "Head over Heels", "host": "Marta", "machine": "Pentagon 128K",
     "app": "Xpeccy+ 2026.12", "players": 2, "maxPlayers": 9, "password": False},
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
                                    "app": "Xpeccy+ 2026.12", "desc": "a=ice-ufrag:x\r\n"}]})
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
