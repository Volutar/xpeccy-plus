# DUMP panel

The Debugger shows memory byte by byte in the **DUMP** panel, and the bytes the registers
point at in **REG-DUMP**. The tools around them find bytes, fill memory, show it as pictures,
save it to a file and load it back. The [MEMMAP panel](debugger-memmap.md) shows which
memory pages the CPU sees, and the [Heat map panel](debugger-heatmap.md) shows which memory
the program uses and how.

## The DUMP panel

```{index} DUMP panel, Bytes per row, Code page
```

```{index} see: hex dump; DUMP panel
```

![The DUMP panel](images/dbg-dump.png)

1. **View** - **CPU**, **RAM**, **ROM** or **DIV**, and for the last three the page and its
   address.
2. **Bytes per row** - **Auto**, **8/row**, **12/row** or **16/row**.
3. **Code page** - **CP437** (the default), **CP1251**, **CP866** or **KOI8-R**: how bytes
   from 128 to 255 show in the text column. **CP437** is the IBM PC's own, with accented
   letters and box drawing; the other three have Cyrillic letters.
4. **Dump** - the address, the bytes in groups of four, and the same bytes as text.
5. **Scrollbar** - drag it to move through memory.

The title of the panel shows the address of the byte under the cursor: **DUMP | #C000**.
The addresses are in the form picked for the Debugger (see
[Hex or decimal](debugger-code.md#hex-or-decimal)).

The cursor marks the same byte in the bytes and in the text. It is filled in the column you
clicked last and outlined in the other. Click a character to put the cursor on its byte.

In the text column, a byte below 32, or 127, shows as a dot. With **Auto**, a row holds as
many groups of four bytes as the panel is wide enough for.

Rest the mouse on a byte, here or in **REG-DUMP**, to see its address and label, its value in
hex, decimal and binary, and the word read from it (see
[Typing a number](debugger-code.md#typing-a-number)).

### Moving around

```{index} Go to address, DUMP panel; go to address
```

| Key | What it does |
|---|---|
| Up, Down | move the cursor one row; at the edge the dump scrolls by one row |
| PageUp, PageDown | scroll one page up or down |
| mouse wheel | scroll by one row |

You can change these keys on the **Hotkeys** page of **Options**. The two presets differ
only in **Go to address**, which also has Ctrl+G in the Modern preset (see
[Debugger keys](hotkeys.md#debugger-keys)):

| Command | Key | Goes to |
|---|---|---|
| **Go to address** | G (Modern: also Ctrl+G) | the address cell of the top row opens for typing |
| **Go to (PC)** | Ctrl+P | the address in PC |
| **Go to (SP)** | Ctrl+S | the top of the stack |
| **Go to (BC)** | Ctrl+B | the address in BC |
| **Go to (DE)** | Ctrl+D | the address in DE |
| **Go to (HL)** | Ctrl+H | the address in HL |
| **Go to (IX)** | Ctrl+X | the address in IX |
| **Go to (IY)** | Ctrl+Y | the address in IY |

Right-click a register's name in the **CPU** panel to move the dump to the address the
register holds.

To go to an address, double-click the address of any row, or select it and press Enter, and
type the address to go to. The dump scrolls so that the address lands on that row. An
address can be a number - hex with a sign, `#8000`, `$8000`, `0x8000` or `8000h`, or
decimal without one, `32768` (see [Typing a number](debugger-code.md#typing-a-number)) -
a label, or a register with a dot in front, such as `.HL`. As in the listing, labels are
offered as you type (see
[Labels offered as you type](debugger-code.md#labels-offered-as-you-type)).

### Editing

```{index} DUMP panel; editing, Allow ROM wr
```

Click a byte and type its new value, two hex digits: it is written, and the cursor goes on to
the next byte, so `3E 01 C9` fills three bytes.

Click a character, and what you type goes into the bytes as text, one after another, in the
code page picked. Backspace goes back a byte. In the text column G is just a letter. To use
G as Go to address, click a byte first.

The new value goes into the byte the dump shows. RAM is always written. Memory the machine
itself cannot write is protected: ROM, divMMC's ROM and its page 3 under MAPRAM, and on the
Next its alternate ROM and the Multiface's ROM. You can write such a byte only with
**Allow ROM wr** ticked in the {icon}`settings` **Options** menu of the **Disasm** panel. A
cartridge is never written.

### CPU, RAM, ROM and DIV

```{index} memory page, DUMP panel; RAM and ROM view, DUMP panel; DIV view
```

**CPU** shows the 64K the CPU sees now, with whatever pages are in it. **RAM** and **ROM**
show one whole 16K page, whether the CPU sees it or not. On the ZX Spectrum Next a RAM page
is 8K and **ROM** has its four ROMs, numbered as in the [MEMMAP panel](debugger-memmap.md)
and in labels.

- **Pg** - the number of the page, up to the last one the machine has;
- the address field - the address the first byte of the page is shown at. Switching the
  view sets it to C000 for RAM and 0000 for ROM.

The rows then show the page and the address, as `07:C000`.

**DIV** shows one 8K page of a [divMMC](divmmc.md)'s RAM, whether it is paged in or
not. On a Next, it shows the divMMC RAM the Next has inside. **Pg** counts the board's
pages, and the address starts at 2000, where the board pages them in.

### Selecting and breakpoints

```{index} Fetch break, Read break, Write break, Copy as hex, Copy as DB, Copy as text, Save as binary file, block; selecting in the dump
```

You select bytes the way you select text in an editor, in the bytes and in the text column
alike:

- a click puts the cursor on a byte and clears the selection. A click on an address puts
  the cursor there, so that you can press Enter and type another address;
- drag from a byte to select up to the byte under the mouse. If you drag past the top or
  the bottom of the panel, the dump scrolls on;
- Shift+click selects from where the selection started, or from the cursor, to the byte
  clicked. Shift with the arrow keys, Page Up and Page Down does the same from the
  keyboard;
- a click with the middle button clears the selection.

In the **CPU** view the **DUMP** and the **Disasm** listing share one selection, so a block
selected here is ready for **View**, **Fill...** and the other block commands of the
listing (see [Selecting a block](debugger-code.md#selecting-a-block)). A **RAM**, **ROM** or
**DIV** view keeps a selection of its own, shown on that page. **Save dump** opens with the
selection of the view that is shown.

![The menu of a selection](images/dbg-dump-select.png)

Right-click to open a menu. A right-click inside the selection keeps the selection. A
right-click elsewhere moves the cursor there and clears the selection.

- **Copy as hex** (Ctrl+C) - the selected bytes in one line, `3E 01 D3 FE`, in hex whatever
  form the Debugger shows. A hex editor pastes this as bytes.
- **Copy as DB** - the bytes as assembler source, a `DB` line for each row of the dump the
  selection covers, with the numbers written the way the Debugger writes them:
  `DB #3E,#01`, `DB 0FEh`, `DB 254`.
- **Copy as text** - the bytes as the text column shows them, in the code page the item
  names, such as **Copy as text (CP866)**. A control code becomes a dot. Use it to read a
  message in a program or to search for it.
- **Save as binary file...** - writes the selected bytes to a file. The file's name is made
  of the image in use, the page and the addresses, such as `exolon_C000-C3FF.bin` or
  `exolon_RAM5_C000-C3FF.bin`. The file goes into the folder the last file went to, at
  first the image's folder.
- **Fetch break**, **Read break** and **Write break** - tick one to stop the machine when
  the CPU runs, reads or writes the byte under the cursor. See
  [Breakpoints panel](debugger-breakpoints.md).

### The FMAPS window on TSConf

```{index} FMAPS, TSConf; FMAPS
```

![The FMAPS window at #0000 in the dump and MEMMAP](images/dbg-fmaps.png)

On the **ZX Evolution (TSConf)**, while port `15AF` (**FMAddr**) has the FMAPS window on,
the **CPU** view draws its bytes in the **FMAPS** color. The dump shows what is in the bank
there, since a read never reaches the window. A write by the program goes to the bank and
also to the palette, the sprite descriptors or a TSConf register. Hold the mouse over a
byte to see which: `FMAPS: CRAM, color #02`, `FMAPS: SFILE, sprite 3`,
`FMAPS: port #15AF`. The **MEMMAP** row `FM` says where the window is (see
[MEMMAP panel](debugger-memmap.md)).

## REG-DUMP

```{index} REG-DUMP panel
```

![The REG-DUMP panel](images/dbg-regdump.png)

**REG-DUMP** shares its place with the **DUMP**. Click its tab to see it. It has a row for
each register that can point into memory - PC, BC, DE, HL, SP, BC', DE', HL', IX and IY. Each
row starts with the register and its value, `HL (5CB0):`, and goes on with the bytes from
that address, as many as fit. It changes with every step, so you see at once what an
instruction is about to read. You cannot edit it.

## Memory Finder

```{index} Memory Finder, Search, Find pattern
```

![The Memory Finder](images/dbg-finder.png)

**Search** in the {icon}`other` **Tools** menu of the **Disasm** panel opens the
**Memory Finder**. So does the **Find pattern** key, Ctrl+F in both presets.

- **Bytes** - up to 8 bytes in hex, separated by colons: `3E:05:C9`.
- **Mask** - for each byte, the bits that must match: `FF` for all of them, `00` for none
  (any byte will do there), `0F` for only the low four bits. Bytes with no mask must match
  in full.
- **Text** - up to 8 characters. Typing text fills **Bytes** with its codes, and typing
  bytes shows them here as text. The case of the letters matters.

{icon}`search` **Find** goes through the 64K the CPU sees, starting from the address at the
top of the listing. The line under the fields says **Found @** and the address, or
**Not found**. The listing and the **DUMP** go to the place found.

## Memory Filler

```{index} Memory Filler, Fill
```

![The Memory Filler](images/dbg-filler.png)

**Fill...** in the {icon}`other` **Tools** menu opens the **Memory Filler**. With a block
selected, the window opens with the block's start and end filled in.

- **Start address**, **End address** - the memory to fill, ends included.
- **Pattern** - up to 8 bytes, separated by colons. The pattern repeats up to the end
  address.
- **Mask** - used by the **Mask** method only: the bits of each byte that the pattern sets.
- The method, how the pattern is written:

| Method | Each byte becomes |
|---|---|
| **Mask** | the pattern in the bits of the mask, the old byte in the rest |
| **Put** | the pattern |
| **Or** | the old byte OR the pattern |
| **And** | the old byte AND the pattern |
| **Xor** | the old byte XOR the pattern |

{icon}`fill` **Fill** writes the memory the CPU sees and closes the window. ROM is written
only with **Allow ROM wr** ticked.

## Memory Sprite Scanner

```{index} Memory Sprite Scanner, Sprite scanner, sprite; finding
```

![The Memory Sprite Scanner](images/dbg-sprite-scanner.png)

**Sprite scanner** in the {icon}`other` **Tools** menu opens the **Memory Sprite Scanner**.
The scanner shows memory as a picture, one bit to a pixel, so that you can find sprites,
fonts and screens by eye. The picture here shows Exolon (Raffaele Cecco, Hewson, 1987).
With **Width** 3, the frames of the running hero stand one under another, and **Columns**
draws the memory that follows them in more columns side by side.

- **Page** - the RAM page read for the addresses from C000 to FFFF. At first it is the
  page the CPU has there.
- **Addr** - the first byte shown.
- **Width** - how many bytes make one line of the picture, 8 pixels each.
- **Height** - how many rows of 8 lines the picture has.
- **Inversion** - swaps black and white.
- **Columns** - if **Width** is narrow, the memory that follows is drawn in more columns
  side by side, every second column in green, to fill the picture.
- **Grid** - shades every other 8 x 8 square, so you can see where the bytes and rows fall.
- **ZX screen** - reads the memory the way the ZX screen lays it out: 6144 bytes from
  **Addr**.

The scrollbar at the right and the mouse wheel move the address by one row of 8 lines.
The {icon}`save-as` button with the floppy and pencil saves the bytes shown - **Width** x
**Height** x 8 of them, or 6144 with **ZX screen** - to a file, as they are in memory.

The scanner window hides when you close the Debugger, and opens again with the Debugger.

## Saving and loading memory

```{index} Save dump, Load dump, Save Memory Dump, Open Memory Dump, Hobeta, memory page; saving
```

**Save dump** and **Load dump** are in the {icon}`floppy` floppy disk menu at the right of
the **Disasm** toolbar. Each has a key of its own (see
[Debugger keys](hotkeys.md#debugger-keys)).

![The Save Memory Dump window](images/dbg-save-dump.png)

**Save Memory Dump** saves a part of memory to a file. **Source** says which memory:

- **CPU** - the 64K the CPU sees now, with whatever pages are in it;
- the memory the machine has, whether the CPU sees it now or not: **RAM**, **ROM**, and
  where the machine has them **Alt ROM**, **divMMC ROM**, **divMMC RAM**,
  **Multiface ROM**, **Multiface RAM** and **Cartridge**. **Page** picks the page. The
  list's tooltip says how big the pages are and how many there are. On a Next, RAM is
  counted in its own 8K pages.

The window opens on what the **DUMP** panel shows: **CPU**, or the RAM, ROM or DIV page
it is on.

Fill in **Start** and **End**, or **Start** and **Length**, in the Debugger's numbers (see
[Hex or decimal](debugger-code.md#hex-or-decimal)). The third field is filled in by itself.
With **CPU** they are addresses. With any other source they count from the start of the
page, and may run on into the pages after it, up to the end of that memory. If you pick
another source, they are set to one whole page. **Page** 0 with **Length** 20000 saves all
the RAM of a 128K. Then pick an item of {icon}`save-as` **Save as...**:

- **...as bin** - the bytes as they are, into a file you name;
- **...as Hobeta** - a `.$C` file, which is a TR-DOS code file. From **CPU** it is named
  after the start address and loads back to it. From a page it is named after the page - `RAM7`,
  `ROM1`, `DIV3`, with the start after a `+` if it is not 0 and the name has room - and
  loads where the CPU sees that page: C000 for RAM, 0000 for ROM, 2000 for divMMC RAM;
- **...to disk A** to **...to disk D** - a code file on the TR-DOS disk in that drive,
  named and placed the same way. If the drive has no disk, it gets a new, formatted one. A
  file saved this way can be up to FF00 bytes long.

![The Open Memory Dump window](images/dbg-open-dump.png)

**Open Memory Dump** loads a file into memory. Use the {icon}`fileopen` button beside
**File** to pick the file. **Source** and **Page** say which memory it goes into, as when
saving. **Start** is where the file is loaded - C000 at first for **CPU**, the start of the
page for the rest - and **Length** and **End** show how far the file reaches. If a file
would run past the end of the memory, it is moved down to end there. A file that is too
long for that memory is not loaded at all. A file loaded into **CPU** can be up to FF00
bytes long. {icon}`ok-apply` **OK** writes the file. It writes into ROM, divMMC ROM, Alt
ROM, Multiface ROM and a cartridge only with **Allow ROM wr** ticked.

## Example: find where the score is kept

1. Play the game until the score shows a number you can recognize, such as 150.
2. Open the Debugger: **Tools > Debugger**.
3. Open the **Memory Finder** (**Tools > Search**). Many games keep the score as digits:
   type the digits in **Text** as the game shows them, leading zeros included, such as
   `000150`. Click {icon}`search` **Find**.
4. **Found @** gives the address, and the **DUMP** shows the digits there.
5. To check it, change a digit in the **DUMP** - `31` to `39` turns a 1 into a 9 - and
   close the Debugger. The next time the game draws its score, it shows the change.

If the text is not found, the game keeps the score in another form. Try the number as
bytes: `01:50` for 150 kept as decimal digits two to a byte, or `96:00` for 150 as a word,
low byte first. To find the code that adds the points, put a **Write break** on the score
(see [Breakpoints panel](debugger-breakpoints.md)).

## Example: save the screen memory to a file

1. Open the Debugger: **Tools > Debugger**.
2. In the {icon}`floppy` floppy disk menu of the **Disasm** toolbar, choose **Save dump**.
3. Pick **CPU** in **Source**. Type `4000` in **Start** and `1B00` in **Length**. **End**
   shows `5AFF`.
4. Click {icon}`save-as` **Save as...** and choose **...as bin**. Name the file, such as
   `picture.scr`.

The file holds the 6912 bytes of the screen, the picture and then its colors, in the same
layout as a `.scr` screenshot (see [Capture menu](capture.md)).

The second screen of a 128K is in RAM page 7. To save it, pick **RAM** in **Source** and 7
in **Page**, then type `0000` in **Start** and `1B00` in **Length**.
