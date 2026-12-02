# Netplay

```{index} Netplay, netplay; session, network play
```

**Tools > Netplay** links copies of Xpeccy+ over the internet. One player hosts a session.
The others find it in a list on a netplay server and ask to join, and the host lets each
of them in. A session holds up to four players: the host and three guests. A guest who
asks to join a full session is turned away.

In this version the link is all there is: Xpeccy+ finds a path between the copies, keeps
it open and shows how fast it is. Playing on one machine together comes in a later version.
Until then, Netplay is only in the development builds (nightly), not in releases.

## Hosting a session

```{index} Netplay; Host, netplay; password, Relay only
```

![The Host a Session window](images/netplay-host.png)

**Tools > Netplay > Host...** opens the window.

1. **Your name** - the name the other players see.
2. **Session** - the session's name in the list. Left empty, it is the machine's name.
3. **Password** - optional. A guest has to type it to join. The server never receives the
   password, and a guest with a wrong one cannot connect.
4. **Server** - the netplay server that keeps the list (see [The server](#the-server)).
5. **Relay only** - your address is never sent to the guests. Everything goes through the
   server's relay instead, which is a little slower. If the server has no relay, nobody can
   join.

Click **Host**. The session goes into the list, and the netplay light comes on in the
status bar (see [The light](#the-light)).

## Letting guests in

```{index} Netplay; Let In, Netplay; Take New Guests, Netplay; dropping a guest
```

![A guest asks to join](images/netplay-asked.png)

When someone asks to join, Xpeccy+ asks you with the guest's name and the version of
Xpeccy+ the guest runs. Click **Let In** or **Refuse**. A guest left without an answer
for two minutes is refused.

While you host, the **Netplay** menu lists the guests, each with its ping and its path:
**direct**, or **relay** for one that goes through the server's relay. Click a guest to
drop it. Untick **Take New Guests** to take the session off the list; the guests who are
in stay. **Leave** ends the session for everyone.

## Joining a session

```{index} Netplay; Join
```

![The Join a Session window](images/netplay-join.png)

**Tools > Netplay > Join...** opens the window.

1. **Server** - the netplay server. **Refresh** asks it for the list again.
2. The sessions that take guests now: their names, hosts, machines and players.
   **Password** says **Yes** if the session has one.
3. **Your name**, and the session's **Password** when it needs one.
4. **Join** asks the host. Double-clicking a session does the same.

The window then says what is going on: it waits for the host to let you in, then finds a
path to the host. When the link is up, the window closes. **Close** before that withdraws
the request.

While you are in a session, the **Netplay** menu shows the host with the ping, and the
other guests. **Leave** leaves the session.

## The light

```{index} status bar; netplay light, ping
```

While you host or join a session, the status bar has a netplay light:

- gray - no one is linked yet;
- green - linked, every link direct;
- amber - linked, and at least one link goes through the relay.

Beside it is the ping in milliseconds: the time a packet takes there and back. The host
sees the largest ping of its guests, and **open** while nobody is in. Hold the mouse over
the light to see every player with its ping and path. What happens in the session, such as
a guest joining or leaving, shows briefly at the left of the status bar.

## When it does not connect

```{index} Netplay; does not connect
```

Xpeccy+ first tries a direct path between the two computers, through both routers. That
works for most home networks. Where it does not, the link goes through the server's relay.
When neither works, the window or the status bar says why:

- **No UDP gets out of this network** - the network lets no game traffic out, as some
  office and hotel networks do. Try another network.
- **No direct path between the two networks, and the server has no relay** - both routers
  are of a kind that blocks direct paths. A server with a relay links them.
- **The server's relay is over its limit for today** - the relay serves a set amount a day.
  Try again tomorrow, or on another server.
- **The password does not match** - check the password with the host.
- **The host refused**, **The host did not answer** - the host clicked **Refuse**, or did
  not answer in two minutes.
- **The session is full** - it has four players already.
- **The session is gone** - the host left, or the session was taken off the list.
- **The connection was lost** - the other side has not been heard from for ten seconds.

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
server; another one typed there is kept for next time. Anyone can run a server of their own: its program and the instructions are in
the `tools/netplay-server` folder of the Xpeccy+ sources.
