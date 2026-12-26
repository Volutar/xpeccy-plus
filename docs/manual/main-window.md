# The main window

```{index} main window
```

![The main window](images/main-window.png)

1. **Menu bar** - every command, with its key beside it.
2. **Toolbar** - the commands you use most, one click away.
3. **Picture** - the machine's screen. Short messages from Xpeccy+ appear in the
   lower left corner of the picture and fade away. The [Console](tools.md#console) lists
   them.
4. **Status bar** - the machine, its tape and drives, speed.

The menus are described in [Menu bar](menu-bar.md), and the buttons in
[Toolbar](toolbar.md). The menu that opens when you right-click the picture is described in
[Right-click menu](context-menu.md).

## Status bar

```{index} status bar, status bar; tape, status bar; drive lights
```

![The status bar](images/status-bar.png)

1. the name of the running machine - click or right-click it to open the list of
   machines;
2. {icon}`tapeGreen` **tape** - the tape light, the block being played (`3/7`) and how far
   the tape is through that block;
3. {icon}`diskGreen` **A: B: C: D:** - a light for each floppy drive the machine has;
4. {icon}`joystick` **joystick** and {icon}`mouse` **mouse** - lit while the running
   program reads them. The tip says so too, and also shows which players use the joystick
   and whether the PC mouse is grabbed;
5. the CPU clock in MHz;
6. frames per second, or **paused**.

![The status bar in two rows](images/status-bar-rows.png)

In a narrow window, such as **View > Size > x1**, the bar has two rows: the machine and the
speed above, the lights below. The number of rows depends on the machine and the width of the
window, so inserting a tape or a disk does not change the window's height.

**Aa**, before the CPU clock, shows while [Crisp Text](view.md#crisp-text) is on. It is gray
while no text on the screen is drawn again.

The tape and drive lights work the same way: dim - nothing is in, gray - a tape or a disk
is in, green - reading, red - writing. The tape light blinks between its color and a
brighter one all the time the tape moves. The selected drive's light is yellow while its
motor turns or its head steps. The number on a drive light is the head's track; a gray light
shows the track where the head stopped.

Hold the mouse over the tape or a drive to see which file is in it. Click it to open the
**Tape Player**, or the **Disk Manager** on that drive's page. Right-click it for a short
menu of the same commands - play, rewind, open, eject.

![The status bar with a divMMC on](images/status-bar-divmmc.png)

While a [divMMC](divmmc.md) is on, the {icon}`cardGreen` **SD** light shows its cards: dim
with no card in, blue with a card in, green while a card is read, red while a card is
written. Click it with either mouse button to open a menu of its cards. You switch the
board itself off from the **Media** menu. While the divMMC is on, the floppy drives are out
of the machine, so their lights are dim and struck through.

![The status bar of a ZX Evolution with a card in](images/status-bar-sd.png)

The two ZX Evolution machines and the ZX Spectrum Next have an
[SD card slot](sd-hdd.md#sd-card) of their own, and so does a machine with a
[Z-Controller](sd-hdd.md#z-controller). On these machines the {icon}`cardGreen` **SD** light
shows that card and lights up the same way. Hold the mouse over it to see the image or
folder in the slot and whether it is write protected. On the Next, it also shows whether
this is the Next's own card. Click it with either mouse button to open the menu of
**Media > SD Card**.

While you host or join a netplay session, a netplay light with the ping stands before the
CPU clock; see [The light](netplay.md#the-light). In a narrow window it shows only the ping;
hold the mouse over it for the rest.

### Frames per second

```{index} FPS, frames per second
```

The status bar shows how many frames a second the machine actually runs at. If the
status bar is hidden, tick **FPS** under **Configure indicators** on the **Appearance**
page of **Options** to see the number in the top right corner of the picture.

## The picture

```{index} picture; mouse, pointer; hiding
```

- A right-click opens the [right-click menu](context-menu.md).
- Drop a file onto the picture to open it (see [Run a program](getting-started.md#run-a-program)).
- Click with the middle button to grab the mouse for a program that uses one. Click
  again to let the mouse go.
- Drag the picture with the left button to move the window, while the mouse is not
  grabbed. In fullscreen, in a maximized window and in the Debugger the window stays put.
- Hold Alt and turn the mouse wheel to change the volume.
- If the pointer stays still over the picture for 2 seconds, it hides itself; move the
  mouse to bring it back. [View > Auto-Hide Pointer](view.md#auto-hide-pointer) turns this
  off.

## Fullscreen

```{index} Fullscreen, Fullscreen; menu bar
```

**View > Fullscreen** hides the menu bar, the toolbar and the status bar. Push the pointer
to the top edge of the screen and hold it there: the menu bar comes down, with the toolbar
if it is shown. They go away again a moment after the pointer leaves them. On macOS the menu
is in the system menu bar, as usual.
