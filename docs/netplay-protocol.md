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
| `PATCH /v1/sessions/<id>` | host | any of `{open, password, players, maxPlayers, name, knock}` | `{}` |
| `DELETE /v1/sessions/<id>` | host | | `{}` - the session ends, waiting guests are refused (`gone`) |
| `GET /v1/sessions/<id>/wait?after=<seq>` | host | | `{events: [...]}` - long poll |
| `POST /v1/sessions/<id>/answer` | host | `{join, accept: true, desc}` or `{join, accept: false, reason}` | `{}` |
| `POST /v1/sessions/<id>/join` | guest | `{name, app}` | 201 `{join, token, ice, poll, knock?}` |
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
- **`knock`** is the host's half of the password check (see Security): 70 hex digits, kept
  by the server as the host last set it and handed to every join after that.
- **Refusal reasons:** the host's own word (up to 24 characters; Xpeccy+ sends `refused`,
  `full`, `no relay`, `password`), `timeout`, `late`, `busy`, `gone`, `cancelled`.
- **Strings** lose control characters and are cut: `name` 40, `host` and guest `name` 24,
  `machine` 32, `app` 40.
- **`app`** from Xpeccy+ is `n<protocol>.<core> Xpeccy+ <version>`, the tag of `HELLO` with
  the core's first 6 hex digits, first as the lobby cuts the rest: a guest's list greys out a
  session it cannot join and says why, and marks one of another core, before Join. One with no
  tag is a build before it.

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
same name (`tools/netplay-server/worker.js`, `DEFAULTS`). A session's `players` and
`maxPlayers` are 1 to 9: the host and the 8 links it holds.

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

**The knock** checks the password before the host is asked, so a guest with a wrong one is
turned away (`password`) without the question. It is the same CPace through the lobby, apart
from the link's: once the server gives the host its session id (the password key's salt), the
host makes a secret it keeps for that id and sets its hello, hex, as the session's `knock`. A
guest makes its own hello for the hello it got with its join, and its description starts with
the line `knock <its hello, hex> <packet, hex>\n`: a sealed packet (as on the link, counter 1)
of `"xpn2-knock "` and the join id, under the key the guest's direction gets. The host takes the
line off and opens the packet; one that does not open, or holds another join's id, is a wrong
password. The server sees both hellos and the packet - nothing to test passwords against, as on
the link - and each knock tries one password, at the join limit's rate. No `knock` with the
join (a server older than it), or no line in the description: the host asks as before, and a
wrong password shows on the link.

## Sync

Once linked, the sides run one machine together on channel 1 of the link
(`src/xcore/npwire.h`, `src/xcore/npsync.cpp`). Every message starts with its type; numbers are
little-endian, strings and byte strings are `[length varint][bytes]`.

The host decides what the machine is; every side runs it. A session has up to 4 slots, the
host's 0 and the guests' 1 to 3, and up to 9 sides: the host and 8 links. Each frame end, each
side that plays latches what its player pressed as a record for its slot; the machine applies
every slot's records at that frame end. A record not heard yet is guessed (nothing new
pressed); when it comes in otherwise, the side goes back to that frame end and runs the frames
again (at most 8 frames on a guess).

Guests hear only the host: it passes each slot's records on to every other guest, empty ones
too, so no guest makes up another's. A side with no slot (a navigator or an observer) runs only
frame ends whose records are all in and never goes back; it sends acks and its checksum, and
nobody waits for it. The host keeps slot 0 whatever its own role: navigating or observing, its
records go on, empty but for what its autostart types. When a slot's player leaves or takes
another role, the host makes the slot's next record let go of everything its records left held
(keys, the Next's rows, pads, mouse buttons, NMI), so nothing stays down on any side.

A side trusts no peer: a guest's record more than 32 frames past the host's frame end is
dropped (it comes again when acknowledged), and a guest that keeps sending such, whose
checksums stay apart three times running, is let go. A guest takes the host's records up to
6000 frames ahead, a STATE no further back than the records it still holds (the frames it keeps,
64, and its guesses: up to 72 frames run again as it comes in), a clock of 256 times the board's
at most, an opened STATE of 64 MB at most, and the card within `CARD`'s bounds; it
greets once, and a second HELLO from a guest let in is ignored.

A frame on a guess writes no medium (a tape, a disk, a hard disk, an SD card, a folder): the
write is marked, and the frame runs again, writing, once every record of it is in - nothing
waits for them. A guest never makes up a record. The host makes up the records it has not heard,
and so makes the writes it marked, before a STATE, as a hold begins (after up to a second for
them to come), and before a change of its own from outside the records (a reset, a hard reset, a
file, another machine, Options, a poke or a cheat, the tape's or the disk window's buttons, the
clock); a side whose session ends makes them on what it knows. A guest makes the writes whose
records are in before a STATE comes in and while it is held; the STATE drops the rest. Its
records the host made up are dropped too, and no side runs the records of the frames a STATE to
all jumps over. The STATE says what the guest's slot holds on the records the machine took, and
the guest's next record lets go of, or presses, what its player's hands do not hold, or do;
after a jump the host puts its own hands right the same way. When the record that lets go for a
player who left would fall in the frames jumped over, the host lets go in its machine first, so
the STATE carries it.

A STATE carries no hard disk image, nor the SD card of any machine but the Next, so a guest's
can go apart from the host's for good where the two sides wrote differently: a write the STATE
dropped; one the host made on records it made up, which a guest had made final on its own (a
guest silent past the hold's second); or one in the frames past a hold's frame end that the
host's records already reached (up to its delay, 8 frames at most), which guests run and the
host never does. A change of the host's that does not settle first stands as it is, what is on a
guess unwritten and the late records for those frames not taken, and its log says so as an error
(none is known to).

A guest's media are the host's STATE's: a tape or disk of its own where the host has none comes
out, and nothing is opened by a path of the host's. A STATE names a tape or disk by a number and
its file name (`4711/game.tap`). The number is the file's own while the host's program runs, so two
files of one name are told apart; the first one is picked at random in each run, so files of
another run or host differ too. The Next's card is named by its file name alone, with no number.
Builds up to 2026.12 send the host's whole paths. A guest must not look any of these up on its own
computer: it keeps the file name to show and gives the medium a name of its own.

A tape no file holds (recorded on, edited, or never saved) goes as the host's deck has it, with
the block being recorded, in the SZX's `TAPE` block under a type of its own, `xtap` (`tape_pack()`
in `src/libxpeccy/tape.c`). It is read from a STATE only, never from a file. Builds up to 2026.12
do not know the type, and such a guest leaves.

A STATE that names a tape or disk without carrying it is not put in, and one whose tape or disk
does not go in is left: the guest leaves saying so. A guest of a host whose Next has no card takes
its own out (back with its next machine). Media a STATE put in are not asked about before a join.

The Next's card goes as an image, in parts, with every STATE: the card a `.nex` opened from a
file made, System/Next alone, or an image file of the host's. Only parts that read other than a
blank card's are sent (zeros, and FF past a short image file's end); a card with too many, an
image file too big, or a folder of the host's own that takes the machine's writes is not sent,
and the guest leaves saying why.

The host is asked about such a folder when a guest says hello. If the host agrees, the folder
becomes read-only for the rest of the session, a folder read again or put in during it too: what
the machine writes stays in memory, and the card goes as any card. If the host refuses, or the
folder's files are more than a card sends, the guest is turned away (`REFUSE` 7).

The host hashes each part, keeps the hashes until the machine writes to the part, and sends a
guest only the parts whose hash differs from what it last sent it. While it hosts it reads the
card ahead, a part at a time between frames, and keeps each part's hash and deflated bytes until
the machine writes to it; a guest let in waits for that (15 s at most), so its STATE holds the
game for no more than the parts written since. A guest's first STATE of a link names the parts
and sends none: the guest takes what it has, its own System/Next's parts too (below), and asks
(`CARDWANT`) for the rest, an ask not counted below. So does a STATE in the middle of a session
that brings another card, to a guest that lacks 8 parts of it or more, if its `HELLO` said it
knows this (flag 4, since 2027.2); one that does not is sent them at once. The guest holds the
card in memory: its writes go there and are thrown away with the session, and writes past what it
holds at most (`CARD`) make it leave saying why. It makes the card from the parts that came, the
parts of the card it holds now that hash alike, those of this card kept from a STATE it could not
take, those in its cache and those of its own System/Next; one that lacks parts asks for them
(`CARDWANT`) and waits for the next STATE, three times running at most (a STATE that answers no
ask is counted apart, 32 in a row at most), then leaves saying the card did not come whole. Its
own card is set aside, back with its next machine; its Write Protect is the host's for the
session.

The guest's cache is a folder `netplay-cards` in its configuration folder: a file a part,
`<hash>.z` (32 hex digits), the part's bytes deflated as they came, written once the part
checked out against a STATE's hash, the least recently used gone past 1 GB. A file is read only
by the hash a STATE names, inflated to the part's length at most and hashed again; one that is
not what its name says is deleted. Nothing of it is sent: the host learns only which of its
parts the guest lacks.

A program's own card is made of System/Next and the program's folder, and since 2027.2 in a way that
gives System/Next the same sectors on every computer and with any program, so a guest with the same
release has most of the card already. On such a card System/Next's folders and files take their
clusters first, the program's after them; System/Next's are dated 2000-01-01 00:00, the program's as
they are; and a file or folder of System/Next with a dot first in its name is left out. A guest
whose cache lacks 8 parts or more makes, once till a STATE goes in, the same volume of its own
System/Next with no program on it, as big as the STATE says the card is, and reads the parts it
lacks there. It looks in the folder of `--next-system` and in the releases unpacked in its
`next-system`, unpacks and downloads nothing, and uses no name or place the host sent: a part is
taken by its hash alone, so a changed file or another release only means that more is asked for. The
look ends after eight parts in a row that do not match the host's. It asks for the rest when it is
through, after 10 s at most; a STATE that comes meanwhile is the one it asks about. What it asks for
tells the host whether it has that release. With a build before 2027.2 on either side, or a card
from a snapshot saved by one, which keeps the older layout, the card goes as before.

- `INPUT` (1), a datagram every frame end: `[frame 4][sum frame 4][sum 8][lead 2][afford][acks n]{[slot][known
  to 4]}[runs n]{[slot][first 4][count]{[length varint][record]}}` - where the sender stands, a
  checksum of a final frame end, how far ahead of the peer it finds itself (1/16 frames, signed),
  what it knows of each other slot, and its own records the peer has not acknowledged yet, oldest
  first. A lost datagram costs nothing; the next has them too. Half of one side's lead less the
  other's is how far apart they run, the time on the way cancelled out: the side ahead runs up
  to 0.5 % slower, and 3 frames ahead waits a frame. Afford is how many frames the sender can
  run again within 80 % of a frame's time; each side puts its own presses enough frames later
  (its delay) that they reach each peer no later than the peer affords. A guest's checksum is of
  its last final frame end of the 50th (0: none yet); the host compares it with its own of that
  frame end, and another sends the machine to everyone again (a STATE). What the machine never
  reads is left out of the sum (the Z80's F, a copy of its flags; the Debugger's Step Out, its
  breakpoints and heat map), so a Debugger on one side moves no sum.
- `HELLO` (2), guest: `[tag][version][commit][machine][flags][fields 8]`; the tag is
  `n<protocol>.<core>`: the protocol a number raised by hand with any change to these messages
  (`NP_PROTO`, now 7), the core 12 hex digits of a hash, made
  at build time with line ends left out, of the sources that decide what the machine does:
  `src/libxpeccy`, `src/ethread.cpp` (the frame loop, the tape traps' catch), `src/filer.cpp`
  (the file types, the host's SZX), and in `src/xcore` `npsync`, `npcard` (the Next's card in
  parts), `machines.cpp`, `szxmount` (a
  STATE's media and card), `tapetrap`, `fastload`, `sysnext*` (the Next's card), `esp*` and
  `serial` (the ESP and its line); and of `config/boot.$B`, which a session starts when the host has
  no other boot file - the files the tree has, untracked ones too, as the build
  compiles them (`cmake/genversion.cmake`). Flags: 1 it joins to observe, 2 to navigate (neither
  takes a slot), neither to play; 4 it takes a card's list alone in the middle of a session too.
  Another protocol is refused; another core plays, both sides told (the
  host by the tag, a guest by the host's row of `ROSTER`): a drift it makes is put right as any
  other, by a STATE. A build before the tag sent its commit first and let in only its own; it is
  refused with the host's version in words. The host keeps a version and a commit to 40 bytes;
  a machine over 64 KB is a broken hello. Fields (`np_print()`) is a hash of what the sum of this
  machine is made of: the names and sizes of the SZX's records and of their fields, those the sum
  passes over, the numbers of the layouts that have no names (a record of plain bytes, as `TRDB`),
  the hold's and the sum's own. It is the same whatever the machine does. Two builds that
  differ in it could never agree on a sum, so the host refuses the guest (`REFUSE` 8); on another
  machine, whose fields they share, they play. So a new field of a machine's needs no raise, nor
  does a new message (one of an unknown type is passed over) or a new extra of a `STATE`. The print
  moves, with no raise, by a number raised by hand: for a plain record's layout (`ext_raw_ver()`,
  refused on the machines that have it), the hold's (`NP_HOLD_VER`) and the sum's rules
  (`NP_SUM_VER`), these two on every machine. A raise is for what the print does not see: a new kind
  of input record, or any change to a message there is.
- `REFUSE` (3), host: `[why][words]`, and with why 2 `[the host's machine][its ROMs' names]`;
  why is 1 a build before the tag, 2 another machine (a guest that has that machine alike
  switches to it and says hello again; one that has not borrows the host's for the session -
  once a join: refused again, the host has the last word), 4 no slot free, 5 a broken hello, 6
  another protocol, 7 the host's Next card is a folder it did not send, 8 the same machine with other
  fields (3 is unused). The words name what differs: both versions, or the
  machine's lines and ROMs.
- The machine, as `HELLO`, `REFUSE` and `STATE` carry it, is text: its id, then each key's last
  value, by key, of the lines its definition is made of as the build put them together
  (inherited, shipped, the user's file) and what the running machine changed on them, then
  `rom.<slot>=<hash>:<bytes>` for each ROM file read, by its bytes, not its name (slots `rom<bank>`,
  `rom<bank>.<KB>` for one that starts inside a bank, `gs`, `font`), `rom.image=<hash>:<bytes>`
  of the whole ROM space they made, and `rom.custom=` for a ROM a snapshot put in. A key whose
  meaning reads another's (the old `joy.buttons`, a `beeper` the build has no name for) is
  put as the value it comes to, so the lines make one machine in any order. Each joystick has a key
  of its own, `input.joy` and `input.joy2`, though a machine's file keeps both in `joy`. A key of the
  user's file that the build does not know is left out, and a word it does not know is put as what the
  build takes it for; a guest sent one it does not know refuses the machine and names it. The user's sound
  and view picks are no part of it. Equal text is the same machine, whatever each build ships;
  a custom ROM of the host's is left out of the comparison, as its STATE brings it, while one
  of the guest's alone is a machine apart. A guest borrows the host's: the lines over the
  code's defaults, each ROM found by its bytes among the files its own ROM folder lists (the
  one named as the host's first, any subfolder, any name), the whole compared after. The id
  must be a plain file name (no folder, no device): it names the machine's NVRAM file; the
  name opens nothing but a keymap of that plain name. The ROMs' names (`<slot>=<offset>:<file
  name>`, the offset in bytes, no folders) are never opened: they say where to look first and
  what is missing.
- `STATE` (4), host: the machine at a frame end, before that frame end's records:
  `[size][deflated]`, opened `[frame 4][your slot, 255: as you were][slots][slot table, 5 bytes
  a slot]{[record]}[held input][loader reads 4][picture so far][clock: seconds 8, ns 8, done 8,
  seed 4, power 4][flash loading][edge loading][tape: 1 auto play, 2 rewind at end, 4 next of a
  set][tape speed: 95..105 %][overclock 8][turbo step 8][fast disk access][machine][its ROMs'
  names][fields 8, as in HELLO][disk with no boot file: 0 off, 1 the boot file, 2 the menu][the boot
  file, Hobeta][SZX][drift][your slot's records known to 4][what they hold: a record][card][extras]`
  (flash and edge as they work: 0 with fast loading off; drift 1: sent for that guest's drift;
  what the slot holds as one record pressing all of it, on its records to that frame end) -
  the records of that frame end beside it, and the SZX with its tape and disks in it and every
  RAM page the checksum takes, past the model's own too (a 128K snapshot on a 48K fills some). Every record
  before the frame is known from it on: nothing earlier is run again. The host's own change to the
  machine (a reset, a file, a poke, the clock, the tape's buttons) is a STATE to every guest, at
  a frame end none of them can have made final yet: two past the last record of the host's they
  may have. A guest on another machine switches to the host's if it has it alike. The host gives
  a guest another role with a STATE to it alone: another slot, or 255 for none; its records of
  the old slot past that frame end are dropped. A guest borrows the host's machine as after
  `REFUSE`. The held input carries whether the keyboard ghosts: the host's setting rules the
  session, and the host's change to it is a STATE like the rest. So does its boot file: every side
  starts the host's on a TR-DOS disk with no boot, and with the menu (each side draws its own) the file too; none
  or a broken one is the file in Xpeccy+. The held input also carries how long a click of the NMI
  button still holds it. The SZX's records also set, for the session, the host's drives (40 or 80
  tracks, sides, an empty one's write protection), cards' lock switches, IDE LBA and DMA, and General
  Sound's reset with the machine; the guest's own come back at the end, a drive's once the host's
  disk is out of it. A card of the guest's own whose lock is on is not written meanwhile, whatever the
  host's says: the machine is answered as the host's. The extras: `[n varint]{[name][must][length varint][bytes]}`, 64 at most,
  for what later builds add. A side passes over a name it does not know, but with must 1 it
  leaves the session and says that the host's Xpeccy+ is newer. One is sent: `cyls` `[4]`, each
  drive's cylinders as a file of its disk has them, 0 with no disk in (the SZX's disk has the empty
  ones past them too, as far as the head goes). The card: `[kind]`, 0 none, 2 a folder of the host's own that takes writes, 3 too big `[non-empty
  parts varint]` (counted no further than past 256; 0: an image file over 4 GB), 1 an image `[serial 4][sectors 4][end 4][read
  only][n varint]{[gap varint][hash 16]}` - its size, where it stops reading (FF past it), 1 if
  it takes no writes whatever its lock switch (which the SZX carries), and each
  part not blank: its number as the gap after the one before (-1 at first) and its hash; serial
  is that of the `CARD` messages sent with it.
- `PLAY` (5), guest: it has caught up (it ran the host's frames as they came, on known records
  only) and its slot may play.
- `PLAYING` (6), host: `[frame 4]` - the guest's slot plays from that frame end; its records
  before it are empty.
- `HOLD` (7), host: `[why: 1 a pause, 2 loading, 3 another, 4 Fast mode, 5 waiting for
  players][frame 4]` - the host's machine runs alone (a pause, autostart, fast loading, Fast
  mode, the Debugger, Options, a wait for guests lost) from that frame end; the guests wait, and the first STATE past that frame ends it.
  A guest let in during a hold gets it at once, before its first STATE.
- `PAUSE` (8), guest: `[on]` - a player's or a navigator's Pause, as the host's Guests' Pause
  says (the roster carries it: 0 the host's alone, 1 everyone's, 2 a request): the host pauses
  or goes on, and so holds everyone; or, with requests, shows the request, and a guest given the
  pause may go on.
- `ROSTER` (9), host: `[rows][this guest's row][Guests' Pause]{[id][slot, 255 none][role]
  [colour][name][tag][version][commit]}` - who is in the session, the host's row first: id 0
  the host, a guest's its link id on the host; role 0 a player, 1 a navigator, 2 an observer;
  a navigator with a slot is a player drawing for a while (see `PEN`);
  colour a pick of 8 for its pointer and marks; its Xpeccy+ as its `HELLO` said (empty: not
  known). Sent to every guest when anything in it changes.
- `POINT` (10): `[owner][flags][count]{[x 2][y 2]}` - a navigator's pointer and pen, in quarter
  dots of the whole frame (every side's border agrees), about 30 a second. Flags: 1 over the
  picture, 2 the button down (the points are a stroke's), 4 a new stroke from the first point.
  A guest sends owner 255 to the host, which puts the guest's id in and passes it on to every
  other guest; anyone else's is dropped. A pointer with no flags is gone: its stroke in hand
  ends.
- `PAUSED` (11), host: `[answer][seconds]` - to a guest's `PAUSE`: 1 the request is shown, 2
  asked again too soon (the seconds to wait), 3 turned down, 4 given (this guest may go on), 5
  the pause is the host's.
- `PEN` (12), guest: `[on]` - a player draws for a while: it takes its hands off its slot (its
  next record lets go of what it held) and the host shows it in `ROSTER` with its slot and role
  1, which lets its `POINT`s through; `[0]` gives the hands back, role 0 again. A guest whose
  host does not show it so within 2 seconds takes its hands back: the host is older and
  ignores the message.
- `WAIT` (13), host: `[seconds left 2][n]{[name][why]}` - the game waits for the guests lost
  (a `HOLD` with why 5 holds it), each by name with why in words, the seconds counting down
  to when the game goes on without them (the host may go on sooner), 65535 for no limit: until
  the host goes on; sent to every guest as it starts and as a guest
  is crossed off. Seconds 0 with n 0: no more waiting. A guest older than
  it ignores the message and shows the hold.
- `CARD` (14), host: the Next's card, sent just before the STATE it goes with, in parts of 1 MB
  (2048 sectors), 256 non-empty at most, an image file of 4 GB at most, each hashed (BLAKE2b, 16
  bytes), held by a guest in 320 MB at most with the machine's writes: a head `[0][serial 4][parts varint][deflated bytes varint]`, then each part `[1][serial
  4][part varint][deflated]`, the part deflated (zlib) to the message's end. Serials are random.
  A guest takes a head's 256 parts at most, a
  part once, inflated to 1 MB at most in whole sectors; a part of another serial than the head's,
  or a broken one, drops what came. The head's bytes show the guest how far it has come.
- `CARDWANT` (15), guest: `[serial 4][n varint]{[part varint]}` - the parts the STATE of that
  serial lacked: the host forgets that it sent them and sends the guest another STATE once what
  it sent before is through, and once the other guests with a list alone have asked too (2 s at
  most); a request of an older STATE than the last it sent that guest, unless it is the last that
  brought a list alone, or one while another is being answered, is let be, and a guest that
  asks more than three times running is let go.
- `AGAIN` (16), host: a new game starts (a reset, another image or machine), sent behind the
  `STATE` that brings it. Each guest's ULA snow message starts again and its Turn Off for Now
  ends. An older guest ignores the message.

Under these messages, the link pings every 250 ms; the share of the last 60 pings with no
answer (the 4 newest left out, still on their way) is its loss. The stream goes in fragments of
1,100 bytes, each numbered; the other side acknowledges the next it expects and, a bit each, which
of the 2,048 after it it holds (8 bytes of bits at least, so a build of protocol 3 reads them),
and takes none further ahead. How many go unacknowledged at once follows the line: 64 at first,
16 to 2,048, more while the round trip stays within 20 ms of the path's own (the least of the
last two minutes), fewer past it and when fragments are lost often; they go spread over the
round trip, so a card on its way delays the game's datagrams on the same path by about 20 ms. A side that ends a link says
why in its bye: `left` (it left, or the host ended the session), `dropped` (the host let the
guest go), or `lost` (the sender stopped hearing the other side, or found the link broken).
A build older than `lost` takes it as `left`.
