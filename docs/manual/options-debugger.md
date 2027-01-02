# Debugger page

```{index} Debugger page
```

![The Debugger page](images/options-debugger.png)

The font, the colors and what the Debugger shows.

```{index} Debugger; font, Debugger; colors, State info, DB in row, DW in row, Max text length, Number format, Numbers (Debugger), Number tips
```

**View**:

- **Font** - the font of all the Debugger's panels. Pick one with the {icon}`font` button
  beside it. The menus keep the font of the rest of Xpeccy+.
- **DB in row**, **DW in row**, **Max text length** - how many bytes, words or characters
  one line of the listing holds when it shows data instead of code. See
  [Disasm panel](debugger-code.md).
- **Number tips** - when the mouse rests on a number in the listing or the dumps, a tip
  shows its hex, decimal and binary. On by default. See
  [Typing a number](debugger-code.md#typing-a-number).
- **Number format** - how addresses and the numbers of the listing are written: `#FFFF`,
  `$FFFF`, `FFFFh` or decimal `65535`. The button on the listing's toolbar and
  Ctrl+Shift+H switch between decimal and hex in the form you pick here. See
  [Hex or decimal](debugger-code.md#hex-or-decimal).
- **Stack offset** - where the **STACK** panel starts, from -16 to 16 bytes from SP. See
  [STACK panel](debugger-stack.md).

**State info** - which blocks the **MEMMAP** panel shows: **Ports**, **Signals**, **Frame**
and **Ray**. You cannot switch **Memmap** off, because the panel's title bar, which you
drag the panel by, is part of it.

**Ports** - the watched ports of the machine that is running. See
[Watched ports](debugger-memmap.md#watched-ports).

**Palette** - the Debugger's own colors, each with a background (**BGR**) and a text
(**TXT**) color. Click a color to change it. Right-click it to go back to the color of
the interface style.

| Color | Where it is used |
|---|---|
| **Header** | the title bars of the panels and the block names of **MEMMAP** |
| **Changed** | a value that changed in the last step |
| **PC** | the line of the listing at PC |
| **Block** | a selected block in the listing and the dump |
| **Break** | the breakpoint marks in the listing, and the bytes in the dump whose breakpoint is on |
| **ID / Label** | the ID field of a disk track, and labels in the listing |
| **Data** | the data of a disk sector |
| **CRC** | the checksums on a disk track |
| **Const** | constants in the listing |
| **FMAPS** | the TSConf FMAPS window in the dump and **MEMMAP** |

If you choose another interface style on the **Appearance** page, these colors go back to
that style's own.

**Misc** - **Auto-load labels**: when you open an image, a `.labels` file of the same name
is loaded too, if there is one. See [Disasm panel](debugger-code.md). **ROM labels**: the
listing shows the names of the routines in known ROMs, and shows their data as data.
**System variables**: instructions show the names of BASIC and TR-DOS variables, as in
`LD HL,(CH_ADD)`. See [ROM labels](debugger-code.md#rom-labels). **Machine in sessions**:
**Save session** stores which machine it is, and **Load session** switches to it.
**Images in sessions**: **Save session** stores which tape and disks are in the machine,
and **Load session** puts them in. See [Sessions](debugger-code.md#sessions).
