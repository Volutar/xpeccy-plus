# Netplay lobby protocol, version 1

How two copies of Xpeccy+ find each other: a host announces a session on a lobby server, a
guest picks it from the list and asks to join, the host accepts or refuses, and the two swap
the descriptions their ICE agents need to open a direct path (or a relayed one). After that the
lobby is out of the way: the game's traffic never passes through it.

The server is `tools/netplay-server/worker.js`; it runs on Cloudflare Workers or, the same
file, under `workerd` on any machine (`tools/netplay-server/README.md`).
`tools/netplay-server/test_lobby.py` checks a server against this page.

## Calls

HTTPS, JSON bodies and replies, under `/v1`. Every call sends a `User-Agent` of its own
(`Xpeccy+/<version>`): a `workers.dev` address refuses HTTP libraries' default ones. Calls
that need a token send it as `Authorization: Bearer <token>`.

| Call | Who | Body | Reply |
|---|---|---|---|
| `GET /v1` | anyone | | `{server: "xpeccy-netplay", protocol: 1, poll, relay}` |
| `GET /v1/sessions` | anyone | | `{sessions: [{id, name, host, machine, app, players, maxPlayers, password}]}` - open sessions only, newest first, at most 200 |
| `POST /v1/sessions` | host | `{name, host, machine, app, players, maxPlayers, password, open}` | 201 `{id, token, ice, poll}` |
| `PATCH /v1/sessions/<id>` | host | any of `{open, password, players, maxPlayers, name}` | `{}` |
| `DELETE /v1/sessions/<id>` | host | | `{}` - the session ends, waiting guests are refused (`gone`) |
| `GET /v1/sessions/<id>/wait?after=<seq>` | host | | `{events: [...]}` - long poll |
| `POST /v1/sessions/<id>/answer` | host | `{join, accept: true, desc}` or `{join, accept: false, reason}` | `{}` |
| `POST /v1/sessions/<id>/join` | guest | `{name, app}` | 201 `{join, token, ice, poll}` |
| `POST /v1/joins/<join>` | guest | `{desc}` | `{}` - once; only now does the host hear of the guest |
| `GET /v1/joins/<join>` | guest | | `{state: "waiting"}`, `{state: "accepted", desc}` or `{state: "refused", reason}` - long poll |
| `DELETE /v1/joins/<join>` | guest | | `{}` - the guest gives up |
| `POST /v1/turn` | host, accepted guest | | `{ice}` - fresh relay credentials |

- **Long polls** are held up to `poll` seconds (25 on a real server) and end at once when
  there is news; an empty end means "ask again".
- **The host's events** carry a `seq` growing by one: `{seq, type: "join", join, name, app,
  desc}` and `{seq, type: "cancel", join}` (the guest gave up, or the host did not answer in
  time). The host passes the last `seq` it has seen as `after`, so a reply lost on the way
  comes again. The wait is also the host's heartbeat: a session whose host has not called for
  60 seconds is dropped.
- **Joining takes two calls,** since the guest needs the `ice` list the join hands out to make
  its description: the join, then the description. A guest's request stands for 120 seconds
  from the join; unanswered, it is refused with `timeout`. One with no description after 30
  seconds is refused with `late` (a description after that gets 409 `late`). The cap of
  guests waiting holds when the description comes: past it, 429 `busy`, and the request is
  refused with `busy`. An answer to a request already settled gets 409 `done`.
- **Relay credentials** handed out with a join end (are revoked) when the request does
  unaccepted; the session's own and its accepted guests' end with the session. A silent host
  dropped by the server keeps them if it had let guests in (it may still be linked to them
  through the relay): they run out at their `ttl`. Only Cloudflare's can be revoked; coturn's
  live out their `ttl`.
- **`desc`** is opaque to the server, up to 8,192 characters: the ICE description the agent
  made (libjuice's SDP text) and what Xpeccy+ adds to it. The host's reaches the guest
  only after the host accepts it, so a guest learns the host's addresses only then.
- **Refusal reasons:** the host's own word (up to 24 characters; Xpeccy+ sends `refused`,
  `full`, `no relay`), `timeout`, `late`, `busy`, `gone`, `cancelled`.
- **Strings** lose control characters and are cut: `name` 40, `host` and guest `name` 24,
  `machine` 32, `app` 40.

## `ice`

`{stun: ["stun:host:port", ...], turn: [{urls: [...], username, credential}], ttl, relay?}`

- `stun` - the servers to learn one's own outside address from.
- `turn` - relay credentials good for `ttl` seconds (12 hours by default); empty when the
  server has no relay. `relay` says why there is none: `limit` (the day's or the address's cap)
  or `error` (the relay's provider did not answer). A relayed path ends when its
  credentials do (Cloudflare drops it shortly after); `POST /v1/turn` gives new ones.
  Xpeccy+ does not call it yet: a link through the relay lasts the `ttl`, 12 hours. Calling
  it before the `ttl` runs out (and handing libjuice the new credentials) is for later.
- Xpeccy+ uses `turn:` addresses over UDP only (libjuice has no TURN over TCP or TLS).

## Errors

`{error, message?}` with the status: 400 `bad-request`, 401 `unauthorized`, 409 `done` (a description sent twice, an answer to a settled request), 403 `closed` (the
host takes no new guests), 404 `gone` (no such session or request) or `not-found`, 429
`limit` (too many requests from one address) or `busy` (8 guests with a description already
waiting for that host), 503 `full` (the server holds as many sessions as it may).

## Limits

Counted per client address (the server's `IP_HEADER`, `CF-Connecting-IP` on Cloudflare):
20 sessions an hour, 60 join requests an hour, 30 list reads a minute, 50 relay credentials a
day; and in all: 500 sessions, 2,000 relay credentials a day. Each is a server variable of the
same name (`tools/netplay-server/worker.js`, `DEFAULTS`).

## Security

The server sees names, the descriptions (the sides' addresses) and who talks to whom; it never
sees what the two sides send each other. The packets between them are sealed with keys the two
agree on over the path itself; with a session password, that agreement also proves both know
the password, which the server never receives - so a server cannot sit in the middle of a
session with a password. Without one it could in principle; the host still accepts every guest
by name.

The agreement is CPace on X25519 (`src/xcore/netplay_crypt.cpp`). The password's key is
Argon2id of the password salted with `"xpeccy+netplay:" + session id` (32 zero bytes with no
password); BLAKE2b keyed with it over `"xpn2-cpace"`, mapped onto the curve by Elligator 2, is
the point each side multiplies its random secret with. The products go in the clear in the
hellos (`[1][version 2][role][32 bytes]`); the two keys, one per direction, are BLAKE2b of
`"xpn2"`, the shared secret, the host's hello key and the guest's. A side with another password
ends up with another secret, so its packets never open; and as a hello fixes the one password
it can be right for, neither the server nor a guest let in learns anything to test other
passwords against offline - each guess takes a connection of its own.
