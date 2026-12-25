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
- {icon}`objective` **Watcher** - watches registers and memory while the machine runs, in its
  window or over the picture; see [Watcher](debugger-watcher.md).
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

```{index} Console, messages; list of, commands
```

![The Console](images/console.png)

**Tools > Console**, or Shift+`` ` `` (on most keyboards, the key under Esc), opens the Console
over the top half of the picture. It lists the last 1000 messages, each with its time, and
the files you open and save outside the Debugger, with their folders: `tape: C:\Games\popeye.tap`,
`snapshot saved: C:\Games\popeye.szx`. For a quick save it adds the name of the game.
Warnings from the event log are yellow and errors are red. They are listed even when the
log is turned off. The list begins with the lines `info` gives (the version, your system,
the folders and so on) and the startup messages, in gray: the machine, the loaded images,
the sound output.

At the bottom you can type a command or the name of a setting and press Enter:

- `video.border` shows a setting and the values it can have, and `video.border full` changes
  it at once. The new value is kept, as if you had set it in Options. With a value that is
  not allowed nothing changes, and the Console says which ones are.
- `toggle video.ratio` switches a yes/no setting to the other value.
- `reset`, `fullscreen`, `quick.save`: every hotkey's action has a name too.
- `open`, `machine`, `dump`, `poke` and others work with files, machines and memory.
- `info` lists what helps to look into a problem: the version, the options Xpeccy+ was
  started with, your system, the libraries, OpenGL, the sound output and the folders.
- `help` lists the commands, and `help border` everything that has to do with the border.

[Commands and settings](console-commands.md) lists them all.

- Tab completes the word you are typing. If several names start with it, press Tab again to
  list them. After the name of a setting, Tab completes its value.
- Up and Down bring back the lines you typed before.
- Page Up, Page Down and the mouse wheel scroll the list, Ctrl+Home and Ctrl+End go to its
  start and end. Yellow marks at the bottom show that there are newer messages below.
- Ctrl+V pastes a line of text.
- With a keyboard layout that is not Latin, such as a Cyrillic one, you can type commands
  without switching it: each key types its Latin letter. File names and other text go in as you type them.
- Esc or Shift+`` ` `` closes the Console.

The machine keeps running while the Console is open, but the keys you press do not reach
it. Your other hotkeys still work, except the ones on the keys you type with. With
Grab Keyboard on, only the Grab Keyboard hotkey works. The Console is not included in
screenshots and videos.

```{toctree}
:maxdepth: 2

console-commands
cheats
netplay
```
