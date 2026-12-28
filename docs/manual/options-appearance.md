# Appearance page

```{index} Appearance page, Style, interface style, Font, Menu bar, Toolbar, Status bar, Always on top, Auto-hide pointer, Configure indicators
```

![The Appearance page](images/options-appearance.png)

- **Style** - **System** (the look of your system) or one of seven bundled styles.
- **Font** - the letters over the picture: messages, [watches](debugger-watcher.md#over-the-picture)
  and the [Console](tools.md#console). At first it is **Terminus Bold**, which comes with
  Xpeccy+. {icon}`font` picks another font, its style and size (28 points at most) from those on
  your computer whose letters are all of one width; {icon}`refresh` goes back to Terminus. If the
  font is not on this computer, Terminus is used.
- **Always on top**, **Auto-hide pointer**, **Menu bar**, **Toolbar**, **Status bar** - the
  same switches as in the **View** menu: see [Always on Top](view.md#always-on-top),
  [Auto-Hide Pointer](view.md#auto-hide-pointer) and
  [Menu Bar, Toolbar and Status Bar](view.md#menu-bar-toolbar-and-status-bar). If the
  menus are in the system's menu bar, as on macOS, there is no **Menu bar** switch.
- {icon}`lamp` **Configure indicators** - which signs are shown over the picture. See
  [Indicators on the picture](#indicators-on-the-picture).

## Indicators on the picture

```{index} Indicators, CPU clock, HALT indicator, Fade out, Snow notice
```

**Configure indicators** on the **Appearance** page of **Options** opens a window where you
choose what is drawn over the picture. Tick the ones you want. **OK** keeps your choice for
the **Options** window, and **Cancel** puts the indicators back as they were:

![The indicators](images/options-indicators.png)

| Indicator | What it shows |
|---|---|
| **Keyboard** | the rows of keys the program is reading (ZX machines only) |
| **Joystick** | on while the joystick is read |
| **Mouse** | on while the mouse is read |
| **Tape** | green while the tape plays, red while it records |
| **Disk** | a floppy with the track its head is on: green when the disk is read, red when it is written, yellow while only the motor or the head moves. Also a card for the SD card: green when it is read, red when it is written |
| **FPS** | frames per second, top right |
| **HALT** | the T-states up to the HALT and in the whole frame, bottom right |
| **CPU clock** | the clock in MHz, bottom right, while the CPU is not on its base clock - turbo or overclock |
| **Messages** | what Xpeccy+ has just done, bottom left: "size x3", "quick save" and so on, up to five at a time. The [Console](tools.md#console) lists them even with this off |
| **Snow notice** | the message, falling snow and blinking snowflake when a game causes ULA snow, and the snowflake while it snows on (see [When a game snows](ula-snow-floating-bus.md#when-a-game-snows)); the snow itself stays |
| **Fade out** | signs and messages fade away instead of vanishing at once, and messages slide to their new places instead of jumping |
| **Icon size** | the size of the signs: **16 x 16**, **24 x 24**, or **Auto (follow scale)** - 16 x 16 in a 1x window and 24 x 24 in a larger one. It also changes the signs in the top right corner |

**Joystick**, **Mouse**, **Tape**, **Disk**, **FPS** and **CPU clock** are drawn on the
picture only while the status bar is hidden. While the status bar is shown, they are in the
status bar instead (see [Status bar](main-window.md#status-bar)). In fullscreen the status
bar is hidden, so there they are drawn over the picture.

The signs stand in a column on the left. A sign stays for half a second after what it shows is
over. While sound is recorded to a WAV file, a blue wave stands in the column too.

A sign in the top right corner also shows the speed mode, as on a video recorder: pause,
rewind with how many seconds back, fast mode, fast forward or slow motion (see
[Speed and time](time.md)).

**View > Indicators and OSD** hides all of this at once (see
[Indicators and OSD](view.md#indicators-and-osd)).
