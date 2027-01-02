# Netplay

```{index} Netplay, netplay; session, network play
```

**Tools > Netplay** lets players on different computers play on one machine together over
the internet. One player hosts a session. The others find it in a list on a netplay server
and ask to join, and the host lets each of them in. Up to four play; one of the slots is the host's.
Others can join as navigators, who point and draw over the picture, or as observers.
Each command of the **Netplay** menu can have a key (see [Hotkeys](hotkeys.md#netplay)).

## Hosting a session

```{index} Netplay; Host, netplay; password, Relay only
```

![The Host a Session window](images/netplay-host.png)

**Tools > Netplay > Host...** opens the window.

1. **Your name** - the name the other players see, the one on the
   [Network page](options-network.md) of **Options**: a change here is kept there too. Until you
   type your own, it is a random one, such as `Player-7K3F`.
2. **Session name** - the session's name in the list. Left empty, it is the machine's name.
3. **Password** - optional. A guest has to type it to join. The server never receives the
   password, and a guest with a wrong one is turned away before you are asked.
4. **Server** - the netplay server that keeps the list (see [The server](#the-server)).
5. **Relay only** - your address is never sent to the guests. Everything goes through a
   relay instead, the server's, which is a little slower.
   With no relay at all, nobody can join.
6. **Without asking** - a guest with the right password comes straight in, and you are not
   asked (see [Letting guests in](#letting-guests-in)).
7. **Guests' Pause** - what a guest's **Pause** does (see
   [Pausing together](#pausing-together)).

**Your name**, **Session name**, **Relay only**, **Without asking** and **Guests' Pause**
start as set on the [Network page](options-network.md), and a change here is kept there.

Click **Host**. The session goes into the list, and the netplay light comes on in the
status bar (see [The light](#the-light)).

## Letting guests in

```{index} Netplay; Let In, Netplay; Take New Guests, Netplay; dropping a guest
```

![A guest asks to join](images/netplay-asked.png)

When someone asks to join, Xpeccy+ asks you with the guest's name and the version of
Xpeccy+ the guest runs. Click **Let In** or **Refuse**. A guest left without an answer
for two minutes is refused.

With **Without asking** on, there is no question: a guest with the right password comes
straight in, and in a session with no password anyone who asks does. **Let In Without
Asking** in the **Netplay** menu turns it on or off while you host.

While you host, the **Netplay** menu lists the guests, each with its ping and its path:
**direct**, or **relay** for one that goes through the server's relay. Click a guest to
kick it. Untick **Take New Guests** to take the session off the list; the guests who are
in stay. **Leave** ends the session for everyone.

## Joining a session

```{index} Netplay; Join
```

![The Join a Session window](images/netplay-join.png)

**Tools > Netplay > Join...** opens the window.

1. **Server** - the netplay server. **Refresh** asks it for the list again.
2. The sessions that take guests now: their names, hosts, machines and how many are in
   each, of 9 at most (players, navigators and observers, the host counted). **Password**
   says **Yes** if the session has one. A session you cannot join is gray; pick it, and the
   window says why: the host runs an older Xpeccy+, or one whose netplay changed. Hold the
   mouse over a session's name to see the host's version.
3. **Your name** - as in the **Host** window.
4. **Join as** - **Player**, to play; **Navigator**, to point and draw over the picture
   without a part in the game; **Observer**, to watch (see [Roles](#roles)).
5. The session's **Password**, when it needs one.
6. **Join** asks the host. Double-clicking a session does the same.

The window then says what is going on: it waits for the host to let you in, then finds a
path to the host. When the link is up, the window closes. **Close** before that withdraws
the request.

While you are in a session, the **Netplay** menu shows the host with the ping, and the
other guests. **Leave** leaves the session.

## Playing together

```{index} Netplay; playing together, Netplay; guest's machine
```

When the host lets you in, your machine becomes the host's: its memory, the tapes and disks
in it, and its settings come over (the light's tooltip says **Getting the host's machine**
meanwhile). A tape or disk of yours where the host has none comes out; one you changed is
offered for saving before you join. From then on both computers run the same machine, frame
by frame. Each player uses their own keyboard and joysticks, and the machine gets both
players' presses.

To join, you need an Xpeccy+ whose netplay is the host's (builds of a few days apart
usually are) and the host's ROMs: the same files, under any name, in any folder of your ROM
folder. Xpeccy+ switches to the host's machine. If the host changed its settings, say added
a Kempston mouse, or runs a machine of its own, your machine takes the host's settings for
the session. They are never saved: your own settings of that machine stay as they were.
Neither is what the session leaves in its CMOS or clock memory: yours is read again at the
next switch of machine.

The same build on both sides plays best. A build that emulates the machine in another way,
say one a day newer, can still join: both sides say **runs a different build** and its
version, and the light's tooltip says **Another build**. The machines may then drift apart now
and then; the host's goes to the guest again (a resync), and the status bar says **Back in sync**.

Xpeccy+ 2027.1 cannot play with older versions: the host refuses the guest, and both see why.
Two later versions may refuse each other on one machine, say the ZX Spectrum Next, and still play on
another.

While the session lasts, the host's settings for fast tape loading, tape speed, the processor
clock and [disks with no boot file](disks.md#the-boot-file) are used too; yours come back when it
ends.

The Next's SD card comes over: the card of a program the host opened, System/Next, or the host's own
card, an image or a folder, up to 256 MB of files (the image itself up to 4 GB). Joining then takes
longer, as long as the connection needs for the card: a message on the picture shows how much of it
has come, and the host's status bar shows it going out. If the host opened a program, before you
joined or since, and your side has the same System/Next release, your side uses its own copy, and
only the program's files and a few MB more come over. Your side has a copy once you have opened a
Next program there. Both sides need Xpeccy+ 2027.2 or later. Your side keeps the card's parts it
got, up to 1 GB in the `netplay-cards` folder of its settings, the oldest going first: joining again
with the same card brings only what changed. What the machine writes to the card on your side is
never saved, and your own card comes back with your next machine. When the host's card is a folder,
Xpeccy+ asks the host before the first guest gets it. If the host agrees, the folder becomes
read-only: what the machine writes from then on stays in memory and is lost at a Hard Reset or when
Xpeccy+ closes. If the host refuses, the guest is turned away. After the session, a Hard Reset makes
the folder writable again.

Other hard disk and SD card images do not come over: start with the same image on every
computer. A program that writes to one can leave the copies different. Your own card with
**Write Protect** on is never written to.

Neither side waits for the other's presses. A machine goes on as if the other player
pressed nothing new, and when their presses arrive, it runs the last few frames again with
them. On a slow link you may see the other player's figure jump a little. How this works is
explained in [How netplay keeps machines together](netplay-inside.md).

## What the host does

```{index} Netplay; host's machine, Netplay; held by the host
```

Only the host controls the machine. On a guest, opening a file, a reset, the tape's buttons, pokes,
**Fast** and the Debugger are refused with **Only the host can do that** in the status bar,
and the **Machine** page of Options is grayed out. What the host does reaches everyone: when
the host opens a file, resets or changes the processor clock, the machine goes to the guests again.
If you have the Debugger open when you join, it closes. Your breakpoints are counted and logged,
but do not stop the machine.

While the host pauses, has the Debugger, Options or a file window open, or runs at full
speed (**Fast**, a tape loading fast), the guests are held: their machine stands still with
the pause sign over the picture, and **Held by the host** says why. It goes on when the
host's machine comes over again. If you join while the host pauses, you see the message too, and
the host's machine comes when the host goes on.

### Pausing together

```{index} Netplay; Guests' Pause, Netplay; asking for a pause
```

What a player's or a navigator's **Pause** does is the host's choice, **Guests' Pause**:

- **Pauses all** - it pauses the game for everyone, and any of you goes on.
- **Asks you** - it asks the host. A bar over the host's picture says who asks: **Pause**
  gives the pause, and so does the host's own **Pause**; **Not now** turns it down, as does
  leaving it for ten seconds. The guest sees the answer in its status bar. A guest turned down
  asks again only half a minute later. The guest given the pause goes on with its **Pause**;
  for the others, only the host does.
- **Off** - only the host pauses; a guest's **Pause** says **Only the host can pause**.

An observer's **Pause** says **Only the host can pause**. The host sets **Guests' Pause** in the
**Host** window, on the [Network page](options-network.md), and during a session in the
**Netplay** menu, where a change reaches the guests at once.

## Roles

```{index} Netplay; Players, Netplay; joysticks of the players, Netplay; observers, Netplay; navigators, Netplay; roles, Netplay; colors
```

![The Players window](images/netplay-players.png)

**Tools > Netplay > Players...** lists everyone in the session, your own row in bold.
**Color** is the color of a navigator's pointer and marks (see
[Pointing and drawing](#pointing-and-drawing)). Each one gets a color of its own on
joining; the host clicks it to pick another. **Role** is what each one does:

- **Player** - with a slot of its own in the machine. Up to four play.
- **Navigator** - no part in the game, but points and draws over the picture for the
  others: as a second pair of eyes, say, that knows the way through the game.
- **Drawing** - a player drawing for a while (see
  [Pointing and drawing](#pointing-and-drawing)); its slot stays its own.
- **Observer** - only watches.

A navigator's or an observer's machine runs only the frames whose presses are all in, so
its picture never jumps back; it keeps three frames in hand, so it goes as smoothly as the
host's, 60 ms later.

**Ping** is the way there and back to each one: the host sees every guest's, a guest the
host's. **Loss** is the share of pings lost in the last 15 seconds. **Version** is each
one's Xpeccy+, its build's commit and core in the tooltip; a build that emulates the machine
in another way than yours is in italics (see [Playing together](#playing-together)).

A guest joins in the role it chose in the **Join** window. The host's {icon}`cancel` at the
end of a guest's row kicks it from the game, once the host says yes; the guest sees
**Dropped by** and the host's name. The host
changes anyone's role with one click, its own too; **Everyone Observes**, a hotkey
with no key of its own at first (see [Hotkeys](hotkeys.md#netplay)), makes every guest an observer
at once, and the host a player. A player becoming an observer, or the other way round, gets
the machine again, as at the join.

A host that navigates or observes still runs the session: its machine leads, and a tape or
disk it opens starts as ever, but its keys, gamepad and mouse no longer reach the game. Its
slot stays its own, so three guests can play beside it. Streaming a game played by others,
say: **Relay only** on, and the host a navigator.

For a player, **Keys** and **Mouse** are on or off. The host changes these, and a change
reaches everyone at once; a guest only sees them. At the start, every player reaches the
keys, and the mouse is the host's. On a machine with a Kempston mouse, a click takes the
mouse into the machine only for the player whose **Mouse** is on; for the others the mouse
stays the window's.

Every player's gamepad goes where that player set it up on their own computer, and the
presses of all add up, as at one keyboard: in a game for two, one player takes the
Kempston and the other the keys or a Sinclair joystick.

## Pointing and drawing

```{index} Netplay; pointers, Netplay; marks, Netplay; drawing over the picture, Marks in shots
```

Navigators point and draw over the picture for everyone in the session. A player draws
too, for a while: **Tools > Netplay > Draw** takes its hands off the game, its slot kept,
and gives it the pen; **Draw** again gives the hands back. The others see **Drawing** in
its row of **Players**. A host with an older Xpeccy+ does not let players draw: the
status bar says so. A navigator's pointer is an arrow in its color, with
its name beside it; at rest for a few seconds, it goes out. Your own is the usual one.

To show something, draw on the picture with the left button held down, or click a place:
a ripple spreads out from it and fades. The others see the line as it is drawn. A drawing
stays while you go on drawing, and fades out a little after your last line, all of it at
once, so there is time to write a word or draw a way through a maze. Over the picture, a
navigator's left button is only the pen: a double click there does not switch to full screen.

Screenshots and videos have no pointers and marks in them, unless **Marks in shots** is
on, on the [Network page](options-network.md).

## When a player leaves

```{index} Netplay; leaving, Netplay; connection lost, Netplay; Waiting for players, Netplay; Rejoin
```

When a guest leaves, the others play on; the last one leaving leaves the host alone. When the host leaves or the link is lost,
the guest's session ends: the machine pauses, and a bar over the picture says why, such as
**Dmytro is not responding**, **Lost connection to Dmytro** or **Dmytro left the game**.
**Rejoin** joins the same session again, **Continue** plays on alone. The machine runs on as the guest's own.
A machine that took the host's settings keeps them until you pick a machine,
the same one too. Until then its **Machine** page in **Options** is grayed out. With
**On session end** set to **My machine** on the [Network page](options-network.md), the
machine you had before joining comes back at once instead, and the game is gone. A side waiting for the other's presses that hears nothing from it for three
seconds takes it as gone.

A side that sends nothing but is still connected is only busy (reading a big file, for
example). The others wait ten seconds for it instead of three.

When a guest loses connection, the host's **On disconnect** on the
[Network page](options-network.md) decides:

- **Continue** - the others play on, as when a guest leaves.
- **Wait for players** - a player who lost connection pauses the game: everyone sees
  **Waiting for players**, who and why, and the time left counting down: 30 seconds, or as
  long as the list beside **On disconnect** says. A guest that rejoins in time ends the wait
  by itself. The host's **Continue** goes on at once; at zero the game continues by itself.
  With **No limit**, no time is shown and the game waits for the host's **Continue**.
- **Wait for anyone** - the same for a navigator or an observer too.

A guest that gets no machine from the host for 20 seconds (a paused host sends none) sees
**Waiting for the host**, with **Wait** and **Leave**.

## The light

```{index} status bar; netplay light, ping
```

While you host or join a session, the status bar has a netplay light:

- gray - no one is linked yet;
- green - linked, every link direct;
- amber - linked, and at least one link goes through the relay.

Beside it is the ping in milliseconds: the time a packet takes there and back, and the
share of pings lost in the last 15 seconds, **loss --** until it is known. The host
sees the largest ping and loss of its guests, and **open** while nobody is in. In a game, **D** and a
number follow: the frames by which your presses reach the machine later, so that the other
side gets them in time. Hold the mouse over the light to see everyone with its ping and
path (a navigator or an observer marked so), and in a game the packets sent again, the delay, the frames run again a second, how
often in the last minute the game waited for the others' presses, and **Resyncs**: how many
times the machines were found apart and the host's went to the guest again. Right-click the
light for the **Netplay** menu. In a narrow window the light may show only the ping; the rest
is in the tip. A player joining
or leaving shows briefly over the picture; other news of the session, at the left of the
status bar, or across all of it when it has two rows.

## When it does not connect

```{index} Netplay; does not connect
```

Xpeccy+ first tries a direct path between the two computers, through both routers. That
works for most home networks. Where it does not, the link goes through the server's relay.
When neither works, the window or the status bar says why:

- **This network blocks UDP** - the network lets no game traffic out, as some
  office and hotel networks do. Try another network.
- **Could not connect directly, and the server has no relay** - both routers
  are of a kind that blocks direct paths. A server with a relay links them.
- **The server's relay hit its daily limit** - the relay serves a set amount a day.
  Try again tomorrow, or on another server.
- **The password does not match** - a window says **Wrong password**. Check it with the host.
- **The host refused**, **The host did not answer** - the host clicked **Refuse**, or did
  not answer in two minutes.
- **The session is full** - it has as many people in it as it takes.
- **No slot is free. Join as an observer** - all four slots are taken, the host's among them.
- **The host runs an older Xpeccy+ ...**, **The host runs Xpeccy+ ... with a newer netplay** -
  one side's Xpeccy+ is from before netplay told builds apart by what they do; it plays only
  with the same build. Update it.
- **... Their netplay versions differ** - the two versions, both named, talk different
  netplay. Use the same build.
- **... They cannot play together on ...** - the two versions emulate this machine too differently.
  Use the same build, or pick another machine.
- **The host's Xpeccy+ is newer and uses something yours does not support** - update your Xpeccy+.
- **The host's machine differs: ...** with **It cannot run here: ...** - what differs
  is named, and what is missing here, say **ROM 0 (name) is not in your ROM folder**: copy
  that file into your ROM folder, then join again.
- **The session is gone** - the host left, or the session was taken off the list.
- **Not responding** - nothing came from the other side for a while (the log says how
  long): its computer or network went down.
- **Lost connection** - the path between the two computers stopped working.

## Privacy

```{index} Netplay; privacy, Netplay; addresses
```

The server sees the names, the sessions and the addresses of the computers that join, but
not what the copies send each other: every packet is sealed with keys the two sides agree
on by themselves. A direct link shows each side the other's internet address. To keep yours
private, as when you stream your screen, host with **Relay only**.

Without a password, a server could in principle place itself between the two sides. With
a password it cannot: the keys depend on the password, which the server never receives.
Nor can it, or a guest let in, try passwords on its own: each guess takes a new connection.

## The server

```{index} Netplay; server, netplay server
```

The netplay server keeps the list of sessions and passes each side's addresses to the
other, so that they can find a direct path. If it has a relay, it also lends it to links
that find no direct path. Apart from the relay, the game's own traffic never goes through
the server.

The **Server** field in both windows sets which server to use. It starts with the Xpeccy+
server, and its list holds both Xpeccy+ servers and those on the
[Network page](options-network.md), so an address you typed over can be picked from there again.
Another one typed there is added to the page. With the first Xpeccy+ server, a host goes
to the second when the first does not answer, and **Join** lists the sessions of both.
Anyone can run a server of their own (see below).

### A server of your own

```{index} Netplay; server of your own, netplay server; running one
```

A server of your own keeps a list for your friends only, or stands in when the Xpeccy+
servers are busy. It runs in either of two places:

- **On Cloudflare**, on a free account. Its relay is Cloudflare's TURN service, which has a
  free monthly allowance.
- **On a Linux machine of your own**, behind an HTTPS proxy such as nginx or Caddy. It
  runs from its folder with nothing installed; for a relay, add a coturn server.

The program and the step-by-step instructions for both are in the `tools/netplay-server`
folder of the Xpeccy+ sources, in its
[README](https://github.com/dotkoval/xpeccy-plus/blob/main/tools/netplay-server/README.md).
When it runs, add its address to **Servers** on the [Network page](options-network.md).
