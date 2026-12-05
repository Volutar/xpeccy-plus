# Network page

```{index} Network page, Netplay; settings, TURN server
```

![The Network page](images/options-network.png)

On the **Network** page of **Options** you set what every [Netplay](netplay.md) session
takes. What belongs to one session (its name, its password, **Relay only**) is set in the
**Host** and **Join** windows.

1. **Your name** - the name the other players see. Left empty, it is **Player**. The
   **Host** and **Join** windows have it too, to change before a session.
2. **Servers** - the netplay servers that the **Server** lists of **Host** and **Join** offer.
   The first ones come with Xpeccy+ and cannot be changed. {icon}`add` adds a server of
   your own: type its address, starting with `https://`. {icon}`cancel` removes the one
   picked. An address typed in **Host** or **Join** is added here too.
3. **TURN servers** - relays of your own, for when the two computers find no direct path.
   The first of them is tried beside the server's relay, and with a server that has none,
   the first two. Give each one its address (`host:port`, port 3478 if none), the user
   name and the password. Only UDP is used. The password is kept in the settings file as
   it is typed.
4. **Test delay** - for testing a game over a slow link: your packets are held back by
   this many milliseconds, so the ping grows by as much. It is **Off** again at each start.
