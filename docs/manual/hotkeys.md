# Hotkeys page

```{index} Hotkeys page
```

![The Hotkeys page](images/options-hotkeys.png)

This page holds the keys of every command, in the Modern or Classic preset or in one of
your own.

```{index} hotkeys, Hotkey List
```

```{index} see: keyboard shortcut; hotkeys
```

If a command has a key, the menu shows the key beside the command's name. You set all the
keys on the **Hotkeys** page of **Options**. The **Hotkey List** action opens that page with
its search box ready. It is not in any menu and has no key in either set, so give it a key
if you want to use it.

## Modern, Classic and Custom

```{index} Preset, Modern, Classic, Custom, hotkeys; preset
```

Two sets of keys come with Xpeccy+. Pick one in the **Preset** list at the top of the
**Hotkeys** page.

- **Modern** - the set a new installation starts with. The commands you use while a program
  runs are on the F-keys and on the block of keys above the arrows: F2 saves, F3 opens, F5
  and F9 are quick save and quick load, F6 is the **Tape Player**, F10 the **Debugger**, F12
  resets. Most of the rest use Alt. Esc is not a hotkey here, so it goes to the machine as
  BREAK.
- **Classic** - the keys of earlier versions of Xpeccy+: F1 opens **Options**, Esc opens
  the **Debugger**, F9 saves the changed disks, F5 records to tape.
- **Custom** - your own keys. It starts as a copy of Modern or Classic and keeps only the
  keys you change. Everything else follows the set it was made from. Once you have changed
  something, the list shows it as **Custom (from Modern)** or **Custom (from Classic)**.

A Spectrum program needs every key the machine has, so Modern uses only the F-keys, the
block above the arrows and Alt, which is not a Spectrum key. Ctrl is Symbol Shift on the
machine, so no hotkey uses Ctrl with a Spectrum key: Ctrl+O types `;` on the machine.
**Options** is Alt+,.

If you pick Modern or Classic, your Custom keys are not deleted: pick Custom again, and your
keys are back. The change takes effect when you click {icon}`ok-apply` **OK** or **Apply**
in **Options**.

```{index} hotkeys; keyboard layout
```

A key works by its place on the keyboard. If a Cyrillic or another layout is switched on in
the system, Alt+M is still Alt+M.

## Change a key

```{index} hotkeys; changing, Alternate, As in Modern, As in Classic
```

The table on the **Hotkeys** page has four columns: **Action**, **Key**, **Alternate** and
**Mouse**. Each action can have two keys, and either one works. The **Mouse** column is
described below. The actions are grouped as in the menus:
**File**, **Machine**, **Time**, **Tape**, **Capture**, **RZX**, **View**, **Input**,
**Tools**, and then the keys of the **Debugger**: **Debugger**, **Disassembler** and
**Memory dump**.

To change a key:

1. Double-click the **Key** or the **Alternate** cell of the action, or select it and press
   Enter.
2. Press the new key with its modifiers - Alt, Ctrl, Shift. A modifier alone is not a key,
   but Tab, Enter and Esc are.
3. Click {icon}`ok-apply` **Confirm**. {icon}`cancel` **Clear** removes that key from the
   action.

Press Delete or Backspace on a selected cell to clear that key right away.

Right-click an action for the same commands and a few more: **Change key...**,
**Change alternate...**, **No keys**, and, on Custom, for a key you changed, **As in Modern**
(or **As in Classic**), which puts the key of the original set back.

If you change a key while Modern or Classic is picked, the list switches to Custom, made from
that set. If Custom already holds changes made from the other set, Xpeccy+ asks first:
Custom then starts again from the set you have picked now, and those changes are lost.

If the key you press already belongs to another action, the emulator says which action and
asks whether to move the key to the new one. The main window and the **Debugger** keep
their keys apart, so F7 can be **Screenshot** in one and **Step in** in the other.

In Custom, a key you changed is shown in bold. Hold the mouse over it to see the key the
original set has for that action. **Reset**, beside the **Preset** list, drops all your
changes and takes Custom back to the set it was made from.

## Mouse

```{index} hotkeys; mouse, double click, Double Click, Dot Address, Volume Up, Volume Down, middle button
```

An action of the main window can also be run with the mouse over the picture: you set this
in the **Mouse** column. It takes a double click, a middle click, and the wheel turned up or
down, alone or with Ctrl, Alt or Shift held. It also takes a left or right click with one of
these keys held. A plain left or right click is not offered: the left one belongs to the
machine (it grabs the mouse and takes the pause off), and the right one opens the menu. On a
Mac, Ctrl with the left button is the system's right click, so you cannot set Ctrl+Left
Click. For a navigator in a [Netplay](netplay.md#pointing-and-drawing) session, the left
button's gestures are off: it draws. The mouse gestures of the two sets are in the tables below.

**Dot Address** (Alt+Left Click) shows the address of the dot under the pointer, and the
address of its attribute, at the bottom of the picture. It keeps showing them while you
drag. If you run it with a key, it takes the dot under the pointer.

To change a gesture, double-click the **Mouse** cell of an action, make the gesture inside
the small window that opens, and click {icon}`ok-apply` **Confirm**. **Clear**, Delete on
the cell or **No keys** removes it. Like a key, a gesture belongs to one action at a time.
If a click and the double click with the same modifiers belong to two actions, the double
click runs both. A gesture works as a tap, so an action that works only while its key is
held, such as **Rewind (Hold)**, does not work with a gesture.

While the mouse is grabbed, the buttons and the wheel go to the machine. The middle click is
the exception: if it is set for **Grab Mouse**, it lets the mouse go; if it is set for
nothing, it is the middle button of the Kempston mouse. With the **Debugger** open,
no gesture works.

## Find a key

```{index} hotkeys; search, Find key
```

Type in the search box to see only the actions whose name, group or key matches: "tape"
shows the tape commands, "F5" shows what F5 does. A key is matched whole, so F1 does not
find F10.

**Find key...** asks you to press a key and puts it into the search, so you see what that
key does. You can also click in its window, as in the **Mouse** column, to put that click
into the search.

## How the keys behave

```{index} hotkeys; Grab Keyboard, hotkeys; holding a key, hotkeys; in other windows, hotkeys; Shift and Ctrl, TS-BIOS
```

**Grab Keyboard.** While the keyboard is grabbed, every key goes to the machine and the
hotkeys stop working, except the hotkey that releases the keyboard. Pressing Ctrl+Alt
together and releasing them with no other key in between also releases the keyboard. See
[Grab Keyboard](input.md#grab-keyboard).

**Menus.** A command picked from a menu or from the toolbar always works, whether the
keyboard is grabbed or not.

**Holding a key.** A held hotkey does not repeat, except **Faster**, **Slower**,
**Overclock Up** and **Overclock Down**, which keep changing the speed while you hold them.
**Rewind (Hold)** goes back in time for as long as you hold its key. **Fast Mode**,
**Slow Motion** and **Fast Forward** each work in one of three ways, which you set on the
**Emulation** page of **Options**: **Toggle**, **Hold**, or **Tap or hold** (the default).
With the default, a short tap switches the mode on or off, and a longer press keeps it on
only while the key is held. See [Speed and time](time.md).

**Shift and Ctrl.** A hotkey's own Shift or Ctrl is not passed to the machine as Caps Shift
or Symbol Shift: Shift+F9 in Modern does not leave Caps Shift pressed. If you hold Shift or
Ctrl with a key and the combination is not a hotkey, the key works as it does alone, and
Shift or Ctrl stays pressed for the machine. So on the ZX Evolution (TSConf), Ctrl+F12
resets into the TS-BIOS setup. Shift+F12 resets with Caps Shift held, so TS-BIOS starts the
boot that its setup gives for Caps Shift, by default `boot.$c` from the SD card.

**Other windows.** In the **Tape Player**, the **Disk Manager**, **Gamepads** and the other
tool windows, the hotkeys on the F-keys, Pause and Scroll Lock, and those with Alt or Ctrl,
still work. A key with no modifier, such as Del, Home or End, belongs to the window, and
Esc closes the window. In a text field, Ctrl with an editing key, such as Ctrl+C or Ctrl+Left,
edits the text and is not a hotkey. On a Mac, the same goes for Cmd and Option. In the **RZX
Player** every hotkey works except Esc.

## macOS

```{index} macOS; hotkeys, Cmd key
```

On a Mac, Cmd takes the place of Alt in the Modern set: Cmd+, for **Options**, Cmd+R for
**Reset**, Cmd+1 to Cmd+6 for the window size. **Open** and **Save** also have the Mac's own
Cmd+O and Cmd+S. A few keys stay on Alt (Option): **Grab Mouse** is Alt+M, since Cmd+M
minimizes a window. **Fullscreen** is Cmd+Ctrl+F or Cmd+Return, and in Modern the
**Debugger** has F10 only. Classic keeps its Alt keys; only **Options** moves from F1 to
Cmd+,.

To let a grabbed keyboard or mouse go, press Ctrl+Cmd together and release them.

The **Hotkeys** page always shows the keys of your system, so check a key there. The tables
below give the keys of Windows and Linux.

## All the keys

```{index} hotkeys; list of all
```

A dash means no key. Where an action has two keys, both are given. In a key, Num means a key
on the numeric keypad: Alt+Num++ is Alt with the keypad plus.

### File

| Action | Modern | Classic |
|---|---|---|
| Open | F3 | F3 |
| Online Library | - | - |
| Slide Show | - | - |
| Recent Files | - | - |
| Reload | - | - |
| Next Tape or Disk | Shift+F3 | Shift+F3 |
| Previous Tape or Disk | - | - |
| SD Card: Eject | - | - |
| SD Card: Refresh | - | - |
| Disk: Open or Shut the Door | - | - |
| Add to Favorites | - | - |
| Save | F2 | F2 |
| Save Changed Disks | - | F9 |
| Quick Save | F5 | - |
| Quick Load | F9 | - |
| Save History | Shift+F9 | - |
| Undo Quick Load | Ctrl+F9 | - |
| Resume Last Session | - | - |

### Machine

| Action | Modern | Classic |
|---|---|---|
| Reset | F12, Alt+R | F12 |
| Reset to 48K | - | - |
| Reset to 128K | - | - |
| Reset to DOS | Alt+F12 | - |
| Reset to Service | - | - |
| Hard Reset | - | - |
| divMMC On/Off | - | - |
| NMI | Shift+F10 | F10 |
| Switch Turbo | Alt+T | Alt+T |
| Overclock Up | Alt+Num++, Alt+= | Alt+Num++ |
| Overclock Down | Alt+Num+-, Alt+- | Alt+Num+- |
| Mute | Alt+U | - |
| Volume Up | Alt+Wheel Up | Alt+Wheel Up |
| Volume Down | Alt+Wheel Down | Alt+Wheel Down |

### Time

| Action | Modern | Classic |
|---|---|---|
| Pause | Pause, Alt+P | Pause |
| Fast Mode | Ins, Alt+Up | Ins |
| Slow Motion | End, Alt+Down | End |
| Fast Forward | Home, Alt+Right | Home |
| Slower | Shift+Num+- | Shift+Num+- |
| Faster | Shift+Num++ | Shift+Num++ |
| Rewind (Hold) | Del, Alt+Left | Del |

### Tape

| Action | Modern | Classic |
|---|---|---|
| Tape Player | F6 | - |
| Tape Play/Stop | F4 | F4 |
| Tape Record/Stop | - | F5 |
| Tape Rewind to Start | Shift+F4 | - |

### Capture

| Action | Modern | Classic |
|---|---|---|
| Screenshot | F7 | F7 |
| Screenshot to Clipboard | Ctrl+F7 | Shift+F7 |
| Screenshot Series | - | Alt+F7 |
| Record Video | Shift+F7 | Ctrl+F7 |
| Record Sound to WAV | - | - |

### RZX

| Action | Modern | Classic |
|---|---|---|
| RZX Player | - | - |
| Record | Shift+F6 | Ctrl+F6 |
| Open and Continue | - | - |
| Add Bookmark | - | - |
| Rollback to Bookmark | - | - |
| Stop and Finalize | - | - |
| Finalize File | - | - |

### View

| Action | Modern | Classic |
|---|---|---|
| Size x1 | Alt+1 | Alt+1 |
| Size x2 | Alt+2 | Alt+2 |
| Size x3 | Alt+3 | Alt+3 |
| Size x4 | Alt+4 | Alt+4 |
| Size x5 | Alt+5 | Alt+5 |
| Size x6 | Alt+6 | Alt+6 |
| Fullscreen | Alt+Return, F11; Double Click | Alt+Return; Double Click |
| Borderless Window | Shift+Double Click | Shift+Double Click |
| Keep Aspect Ratio | - | Alt+R |
| Integer Scale | - | - |
| Crisp Text | Alt+C | Alt+C |
| Anti-flicker | Alt+N | Alt+N |
| Reload Shader | - | - |
| Menu Bar | - | - |
| Virtual Keyboard | Alt+K | Alt+K |
| Watches | - | - |
| Indicators and OSD | - | - |

### Input

| Action | Modern | Classic |
|---|---|---|
| Grab Keyboard | ScrollLock, Alt+G | Alt+G |
| Type BASIC by Letters | - | - |
| Grab Mouse | Alt+M; Middle Click | Alt+M; Middle Click |
| Gamepads | - | - |

### Tools

| Action | Modern | Classic |
|---|---|---|
| Cheats | - | - |
| Debugger | F10, Ctrl+Pause | Esc |
| Screen | - | Alt+S |
| Sound Chips | - | Alt+A |
| Heat Map | - | - |
| Console | Shift+`` ` `` | Shift+`` ` `` |
| Dot Address | Alt+Left Click | Alt+Left Click |
| Options | Alt+, | F1 |
| Hotkey List | - | - |

### Netplay

The [Netplay](netplay.md) commands have no keys in either set: give them keys if you want.
When a command cannot be done at the moment, its key says why over the picture.

| Action | Modern | Classic |
|---|---|---|
| Host | - | - |
| Join | - | - |
| Players | - | - |
| Draw | - | - |
| Everyone Observes | - | - |
| Take New Guests | - | - |
| Let In Without Asking | - | - |
| Leave | - | - |

### Debugger keys

```{index} hotkeys; Debugger
```

These work in the **Debugger** window. **Options**, **Open**, **Save**, **Reset**,
**Virtual Keyboard**, **Screen**, **Sound Chips** and **Heat Map** from the tables above work
there too.

| Action | Modern | Classic |
|---|---|---|
| **Debugger** | | |
| Step in | F7 | F7 |
| Step over | F8 | F8 |
| Step out | Shift+F8 | F6 |
| Fast step | Alt+F7 | Alt+F7 |
| Stop here | F4 | F9 |
| Trace | Ctrl+T | Ctrl+T |
| Load dump | Ctrl+O | Ctrl+O |
| Save dump | Ctrl+Shift+S | Ctrl+S |
| Load session | - | - |
| Save session | - | - |
| Find pattern | Ctrl+F | Ctrl+F |
| Switch labels | Ctrl+L | Ctrl+L |
| Decimal numbers | Ctrl+Shift+H | Ctrl+Shift+H |
| Show labels list | - | - |
| Reload file | - | - |
| Close | Esc | Esc |
| **Disassembler** | | |
| Jump to PC | Home | Home |
| Set PC | End | End |
| Breakpoint | Space | Space |
| Breakpoint on read | Alt+Shift+Space | Alt+Shift+Space |
| Breakpoint on write | Ctrl+Space | Ctrl+Space |
| Breakpoint on CPU address | Shift+Space | Shift+Space |
| Bookmark 1 | Ctrl+1 | Ctrl+1 |
| Bookmark 2 | Ctrl+2 | Ctrl+2 |
| Bookmark 3 | Ctrl+3 | Ctrl+3 |
| Bookmark 4 | Ctrl+4 | Ctrl+4 |
| Bookmark 5 | Ctrl+5 | Ctrl+5 |
| Go to bookmark 1 | Alt+1 | Alt+1 |
| Go to bookmark 2 | Alt+2 | Alt+2 |
| Go to bookmark 3 | Alt+3 | Alt+3 |
| Go to bookmark 4 | Alt+4 | Alt+4 |
| Go to bookmark 5 | Alt+5 | Alt+5 |
| Jump to operand | Alt+Right | F4 |
| Return | Alt+Left | F5 |
| Go to address | G, Ctrl+G | G |
| **Memory dump** | | |
| Go to address | G, Ctrl+G | G |
| Go to (PC) | Ctrl+P | Ctrl+P |
| Go to (SP) | Ctrl+S | Ctrl+S |
| Go to (BC) | Ctrl+B | Ctrl+B |
| Go to (DE) | Ctrl+D | Ctrl+D |
| Go to (HL) | Ctrl+H | Ctrl+H |
| Go to (IX) | Ctrl+X | Ctrl+X |
| Go to (IY) | Ctrl+Y | Ctrl+Y |
