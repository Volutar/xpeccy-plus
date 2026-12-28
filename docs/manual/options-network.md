# Network page

```{index} Network page, Netplay; settings, Netplay; server of your own
```

![The Network page](images/options-network.png)

On the **Network** page of **Options** you set what every [Netplay](netplay.md) session
takes, what the **Host** window starts with, and the servers both windows list.

**Netplay**:

1. **Your name** - the name the other players see. Until you type your own, it is a random one,
   such as `Player-7K3F`; empty the field to get another. The **Host** and **Join** windows have
   it too; a change there is kept here.
2. **Marks in shots** - the navigators' pointers and marks, your own among them, go
   into screenshots and videos too (see
   [Pointing and drawing](netplay.md#pointing-and-drawing)). Off, only the window shows
   them.
3. **On session end** - the machine you go on with after a session you joined:
   **Host's machine** runs on with the game, its settings never saved; **My machine**
   brings back the one you had before joining, and the game is gone (see
   [When a player leaves](netplay.md#when-a-player-leaves)).
4. **Test delay** - for testing a game over a slow link: your packets are held back by
   this many milliseconds, so the ping grows by as much. It is **Off** again at each start.

**Hosting** - what the **Host** window starts with; a change there is kept here. A
session's password is set only in that window.

5. **Session name** - your session's name in the list. Left empty, it is the machine's name.
6. **Relay only** - your address is never sent to the guests (see
   [Hosting a session](netplay.md#hosting-a-session)).
7. **Guests' Pause** - what a guest's **Pause** does: pauses the game for everyone, asks
   you, or nothing (see [Pausing together](netplay.md#pausing-together)).
8. **On disconnect** - what a guest losing connection does: the game continues, or waits
   for a player, or for anyone, to rejoin; beside it, how long: 30 s, 1 min, 5 min or
   **No limit**, until you continue (see
   [When a player leaves](netplay.md#when-a-player-leaves)).
9. **Without asking** - a guest with the right password comes straight in, with no
   question to you; in a session with no password, anyone who asks does.
10. **Host at start** - Xpeccy+ hosts a session as set here each time it starts, with no
   password (`--password` gives one, see [Command line](command-line.md#netplay)).

**Servers**:

11. The netplay servers that the **Server** lists of **Host** and **Join** offer. The first
    ones come with Xpeccy+ and cannot be changed. {icon}`add` adds a server of your own:
    type its address, starting with `https://`. {icon}`cancel` removes the one picked. An
    address typed in **Host** or **Join** is added here too.
12. **Run your own server** - opens [A server of your own](netplay.md#a-server-of-your-own)
    in this manual.
