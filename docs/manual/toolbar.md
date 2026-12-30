# Toolbar

```{index} toolbar, toolbar; customizing, Restore Default Buttons, Icon Size, Lock Toolbar
```

By default the toolbar has {icon}`fileopen` **Open**, {icon}`floppy` **Save**,
{icon}`shutdown` **Reset**, {icon}`model-zx48` **Model**, {icon}`tape` **Tape Player**,
{icon}`fdd_disk` **Disk Manager**, {icon}`fullscreen-16` **Fullscreen**,
{icon}`vkeys` **Virtual Keyboard**, {icon}`gamepad` **Gamepads**, {icon}`bug` **Debugger**,
{icon}`other` **Options** and {icon}`speaker` **Mute**, and at the right end
{icon}`time-rewind` **Rewind**, {icon}`time-slow` **Slow Motion**,
{icon}`time-pause` **Pause**, {icon}`time-ffwd` **Fast Forward** and
{icon}`time-fast` **Fast Mode**.

Right-click the toolbar to change it:

- **Buttons** - every command that can be a button, in groups. Tick the ones you want.
- **Remove** - removes the button you right-clicked.
- **Add Separator Here**, **Add Space Here** - add a line or a gap between groups.
- **Icon Size** - **Auto** (the default) uses 24 x 24 while every button fits the window's
  width, and 16 x 16 if they do not. The other choices are always 16 x 16 or always
  24 x 24.
- **Restore Default Buttons** - puts back the set above.
- **Lock Toolbar** - on by default, so a slip of the mouse cannot move a button.
- **Hide Toolbar** - hides the toolbar; **View > Toolbar** brings it back.

To move a button, untick **Lock Toolbar** and drag the button.

If the buttons do not fit the window, click » at the right end of the toolbar. In a window
it shows the toolbar in more rows. In fullscreen and in a borderless window it lists the
other buttons in a menu.

```{index} Mute, volume
```

The arrow beside **Mute** opens a volume slider, the **Board filter**'s choices and the
**Output filters** (**Low cut** and **High cut**). You can also change the volume with Alt
and the mouse wheel over the picture.

## The buttons

```{index} toolbar; buttons
```

**Buttons** in the toolbar's right-click menu lists every command that can be a button,
in groups. Each button does the same as the menu command of the same name, which is
described on that menu's page:

| Described in | Buttons |
|---|---|
| [File menu](files.md), [Favorites menu](favorites.md) | **Open...**, **Favorites**, **Online Library...**, **Slide Show...**, **Reload**, **Save...**, **Save Changed Disks** |
| [Capture menu](capture.md) | **Screenshot**, **Screenshot to Clipboard**, **Record Video**, **Record Sound to WAV...**, **Record...** (RZX), **RZX Player** |
| [Machine menu](machines.md) | **Model**, **Reset**, **NMI**, **Turbo Mode** |
| [Speed and time](time.md) | **Pause**, **Fast Mode**, **Fast Forward**, **Slow Motion**, **Rewind** |
| [Media menu](media.md) | **Tape Play/Stop**, **Tape Record/Stop**, **Tape Player**, **Disk Manager**, **Cartridge**, **divMMC**, **SD Card**, **Drives** |
| [View menu](view.md) | **Fullscreen**, **Keep Aspect Ratio**, **Size**, **Display**, **ZX Palette**, **Virtual Keyboard** |
| [Input menu](input.md) | **Grab Keyboard**, **Grab Mouse**, **Keymap**, **Gamepads** |
| [Tools menu](tools.md) | **Cheats...**, **Debugger**, **Screen**, **Sound Chips**, **Heat Map**, **Options...** |
| [Mute](machines.md#mute) | **Mute** |

Clicking a button for a menu - **Model**, **Turbo Mode**, **Size** and the like - opens
that menu. Clicking a button with an arrow beside it runs its command, and the arrow opens
its menu: **Reset** lists the ROMs, **Disk Manager** the drives, **divMMC** the cards,
**Gamepads** the joysticks, **Debugger** its windows, **Mute** the volume slider and the
sound's filters.

**Rewind** has no menu item. It works only while you hold down its button or its key. The
time buttons work the same way as their keys (see
[How the keys work](time.md#how-the-keys-work)).
