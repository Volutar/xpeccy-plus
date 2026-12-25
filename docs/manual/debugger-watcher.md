# Watcher

```{index} Watcher, watch
```

![The Watcher](images/dbg-watcher.png)

The **Watcher** window shows the registers and some places in memory, and follows them
while the machine runs. Open it with **Tools > Watcher** in the main window, or with
**Watcher** under the {icon}`other` **Tools** button over the listing.

1. **CPU** - the registers, in hex or decimal as in the [CPU panel](debugger-cpu.md).
   IFF1 and IFF2 are shown as marks.
2. **MEMORY** - the watches, two rows each.
3. The four memory banks, from `#0000` to `#C000`: ROM or RAM, and the page.

In the picture, the game Exolon is running, with a file of labels loaded for it. `AMMO` is
its ammo counter: the first byte, `63`, is 99 rounds. `VITORC + 0x60` is the second frame
of its hero's sprite. `SP` is the stack, and `[SP]` is the code the routine will return
to. `0x3D00` is the start of the font in ROM.

Right-click the **MEMORY** list and choose **Add watcher** to add a watch, or
**Delete watcher** to remove the selected one. **Show over the picture** in the same menu
puts the selected watch [over the picture](#over-the-picture). Double-click a watch to change
it.


```{index} Watcher Editor
```

![The Watcher Editor](images/dbg-watcher-editor.png)

The **Watcher Editor** has:

- **Type** - **CPU addr** reads memory through the current CPU mapping. **RAM addr** and
  **ROM addr** read physical memory. In a physical watch, a label gives its page as well as
  its offset;
- **Expression** - an address, in the same syntax as a condition (see
  [Conditions](debugger-breakpoints.md#conditions)): `HL`, `0x5C3A`, `IX + 5`, `[0x5C53]`,
  a label. The {icon}`label` button beside it opens the list of labels, and the label you
  pick there goes into the field;
- **Show over the picture** - the watch is also shown in the main window, see
  [below](#over-the-picture). **Name** is what it is called there. If the field is empty, the
  expression is shown. **Value** is how much of the memory is read, **Byte** or **Word**,
  and how it is written: **Hex**, **Decimal** or **Signed**. A word is read low byte first,
  as the Z80 keeps it. **Dump** shows eight bytes from the address on, always in hex.

{icon}`checkbox` **OK** accepts the watch only if the expression is correct. The first row
of a watch shows its type, its expression and its value as an address, written the same
way as the Debugger's other addresses (see
[Hex or decimal](debugger-code.md#hex-or-decimal)). The second row shows the 16 bytes that
start at that address, in groups of four. `??` means the expression cannot be worked out at
the moment.

On the Next, a label in a **CPU addr** watch follows MMU paging. If its page is not mapped,
the watch shows `??`. A **RAM addr** watch still reads the label's own RAM page.

## Over the picture

```{index} Watcher; over the picture, Watches, Show over the picture
```

![Three watches over the picture](images/watches-picture.png)

The watches with **Show over the picture** on are drawn over the picture while the machine
runs: the name on the left and the value on the right. In the picture, they are Exolon's
ammo and grenades, and a word of its memory in hex. The letters grow with the window. Their
font is set on the [Appearance page](options-appearance.md) of **Options**.

Drag the block with the left mouse button to put it where you want. It keeps its distance from
the nearest corner of the picture when you resize the window. You cannot drag it while the mouse
is grabbed, while the Debugger has the machine stopped, or in netplay while you draw or point
with the mouse.

**View > Watches** hides and shows the block. It has no key at first; you can give it one in
**Options > Hotkeys**.

Screenshots and videos have the block if their **Source** is **Screen**. With **RAW frame**
they have the machine's picture alone. See [Video page](options-video.md#screenshots).

## Kept for each game

Xpeccy+ keeps the watches and the place of the block for each image you open, in the file
`watches.json` in the config folder. The image is recognized by its contents, so it can be
renamed or moved. If the contents change, as when you build your own program again, it is
recognized by its path.

The watches you add before you open any image are used for every image that has no watches of
its own. A game's watches stay after a reset, or when you take its tape or disk out.

A [session](debugger-code.md#sessions) has the watches too, so they go to another computer with
it.

## Watched ports

The **PORTS** block of the **MEMMAP** panel shows the last value on the ports you choose.
See [Watched ports](debugger-memmap.md#watched-ports).
