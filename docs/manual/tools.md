# Tools menu

```{index} Tools
```

The **Tools** menu has the windows for looking into the machine and changing it, and the
settings. The right-click menu over the picture has the same windows under **Tools**, and
**Options...** at the bottom.

- {icon}`cheats` **Cheats...** - trainers and pokes for the program that runs; see
  [Cheats](cheats.md).
- {icon}`bug` **Debugger** - stops the machine and shows what is inside it; see
  [Debugger](debugger.md).
- {icon}`objective` **Watcher** - watches registers and memory while the machine runs; see
  [Watcher](debugger-watcher.md).
- {icon}`rulers` **Screen** and {icon}`note` **Sound Chips** - two panels of the Debugger in
  windows of their own, described below.
- {icon}`memory` **Heat Map** - the Debugger's heat map in a window of its own; see
  [Heat Map window](debugger-heatmap.md#heat-map-window).
- **Console** - the messages from Xpeccy+ since it started, described below.
- **Netplay** - hosting a session over the internet, joining one, and who is in it; see
  [Netplay](netplay.md).
- {icon}`other` **Options...** - the settings; see [Options](options.md). On macOS it is
  **Settings...** in the application menu.

## Screen and Sound Chips windows

```{index} Screen window, Sound Chips window, Show in its own window
```

![The Screen window](images/dbg-screen-window.png)

![The Sound Chips window](images/dbg-sound-window.png)

**Tools > Screen** and **Tools > Sound Chips** move the **Screen** and **Sound Chip**
panels out of the Debugger into windows of their own. Choosing the same command again puts
the panel back. In the Classic preset the keys are Alt+S and Alt+A. The Modern preset has
no keys for them.

The button at the top right of each panel, {icon}`display` **Show in its own window**, does
the same. In the window the button is pressed in. To put the panel back in the Debugger,
click the button again or close the window. While the panel is out, its tab in the Debugger
says so and shows a **Bring it back** or **Bring them back** button.

The windows work without the Debugger. While the machine runs, they follow it, with one
picture a frame (in fast mode, one in ten frames). They have the same settings as the
panels. Each window keeps its place and size. If a window was open when you quit, it opens
again at the next start.

## Console

```{index} Console, messages; list of
```

![The Console](images/console.png)

**Tools > Console**, or Shift+`` ` `` (on most keyboards, the key under Esc), opens the Console
over the top half of the picture. It lists the last 1000 messages, each with its time.
Warnings from the event log are yellow and errors are red. They are listed even when the
log is turned off.

- The Up and Down arrows, Page Up, Page Down, Home, End and the mouse wheel scroll the list.
  Yellow marks at the bottom show that there are newer messages below.
- Esc or Shift+`` ` `` closes the Console.

The machine keeps running while the Console is open, but the keys you press do not reach
it. Your other hotkeys still work, except the ones on the keys that scroll the list. With
Grab Keyboard on, only the Grab Keyboard hotkey works. The Console is not included in
screenshots and videos.

```{toctree}
:maxdepth: 2

cheats
netplay
```
