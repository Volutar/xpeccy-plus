# Netplay lobby server

The server Xpeccy+'s netplay finds sessions through: the list, the join requests, the relay's
credentials. The protocol is [`docs/netplay-protocol.md`](../../docs/netplay-protocol.md). The
game's own traffic never passes through it.

- `worker.js` - the server: a Cloudflare Worker with one Durable Object.
- `wrangler.toml` - its settings on Cloudflare.
- `workerd.capnp` - its settings under [workerd](https://github.com/cloudflare/workerd),
  Cloudflare's open-source runtime, on a machine of your own.
- `run-lobby.sh` - runs it on a Linux server from its folder, nothing installed.
- `test_lobby.py` - the protocol test (Python 3, nothing to install).
- `check_relay.py` - checks a running lobby's relay: a credential from the lobby, an address
  from the relay.

## Trying it here

Take `workerd` for your system from its [releases](https://github.com/cloudflare/workerd/releases)
(`workerd-windows-64.gz`, `workerd-linux-64.gz`, ...), unpack it, then:

    python test_lobby.py --workerd path/to/workerd

The test starts its own server with short timings on port 18787 and stops it at the end.

## On a server of your own

Linux with glibc 2.35 or newer (Ubuntu 22.04 and on), an HTTPS proxy in front (nginx, Caddy),
and coturn for the relay if you want one.

The quick way installs nothing: copy this folder to the server and, as any user,

    ./run-lobby.sh start

It fetches `workerd` into the folder, starts the lobby on 127.0.0.1:8787 and prints the lines
for nginx (step 3 below) and for starting it with the machine. Its settings, the relay among
them (none at first), are in `lobby.env` beside it. `./run-lobby.sh stop` stops it; removing
the folder removes everything.

As a service, with coturn for the relay:

1. Put `worker.js`, `workerd.capnp` and the `workerd` binary in a folder of their own, e.g.
   `/opt/xpeccy-netplay`, with an empty `data/` beside them, owned by a user of its own.
2. A systemd unit:

       [Unit]
       Description=Xpeccy+ netplay lobby
       After=network-online.target

       [Service]
       User=netplay
       WorkingDirectory=/opt/xpeccy-netplay
       ExecStart=/opt/xpeccy-netplay/workerd serve workerd.capnp
       Environment=NETPLAY_IP_HEADER=x-real-ip
       Environment=NETPLAY_TURN_MODE=coturn
       Environment=NETPLAY_TURN_URLS=turn:lobby.example.org:3478?transport=udp
       EnvironmentFile=/etc/xpeccy-netplay.env
       Restart=always

       [Install]
       WantedBy=multi-user.target

   `/etc/xpeccy-netplay.env` (readable by root only) holds `NETPLAY_TURN_SECRET=<a long
   random string>`, the same as coturn's `static-auth-secret`.
3. nginx, inside the host name's `server { ... }` with its certificate:

       location /v1 {
           proxy_pass http://127.0.0.1:8787;
           proxy_set_header Host $host;
           proxy_set_header X-Real-IP $remote_addr;
           proxy_read_timeout 60s;
       }

   Or under a path of a site already there (the lobby's address is then
   `https://example.org/netplay`):

       location /netplay/ {
           proxy_pass http://127.0.0.1:8787/;
           # and the same three lines as above
       }

4. coturn (`apt install coturn`), `/etc/turnserver.conf`:

       listening-port=3478
       realm=lobby.example.org
       use-auth-secret
       static-auth-secret=<the same string>
       min-port=49160
       max-port=49200
       no-tcp-relay
       no-tls
       no-dtls
       no-cli
       # never relay into the server's own networks
       denied-peer-ip=0.0.0.0-0.255.255.255
       denied-peer-ip=10.0.0.0-10.255.255.255
       denied-peer-ip=127.0.0.0-127.255.255.255
       denied-peer-ip=169.254.0.0-169.254.255.255
       denied-peer-ip=172.16.0.0-172.31.255.255
       denied-peer-ip=192.168.0.0-192.168.255.255
       denied-peer-ip=::1
       denied-peer-ip=fc00::-fdff:ffff:ffff:ffff:ffff:ffff:ffff:ffff

   Open UDP 3478 and 49160-49200 in the firewall. Without a relay, leave `NETPLAY_TURN_MODE`
   out: sessions then connect only where a direct path exists.
5. Check it: `python test_lobby.py --server https://lobby.example.org`, and the relay from
   another machine: `python check_relay.py https://lobby.example.org`.

In Xpeccy+, the Server field of the Host and Join windows takes the lobby's address
(`https://lobby.example.org`).

## On Cloudflare

A free account runs it within its daily limits (100,000 requests; the one Durable Object's
duration stays under the free allowance however busy it is). The relay is Cloudflare Realtime
TURN, 1,000 GB a month free; creating its key may ask for a payment method.

1. Workers & Pages -> Create -> a Worker named `xpeccy-netplay`; paste `worker.js` as its
   code, or deploy this folder with `npx wrangler deploy`.
2. Realtime -> TURN -> create a key; put its id and API token in the Worker's secrets as
   `TURN_KEY_ID` and `TURN_KEY_TOKEN` (`npx wrangler secret put ...`, or Settings ->
   Variables and Secrets). `TURN_MODE` is `cloudflare` in `wrangler.toml`.
3. Check it: `python test_lobby.py --server https://xpeccy-netplay.<your subdomain>.workers.dev`
   and `python check_relay.py` with the same address.

## Limits and timings

Every limit in `DEFAULTS` at the top of `worker.js` can be set by a variable of the same name
(on Cloudflare in `[vars]`, under workerd as `NETPLAY_<NAME>` for the ones `workerd.capnp`
lists).
