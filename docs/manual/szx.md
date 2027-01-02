# SZX snapshots

```{index} SZX; format, snapshot; SZX format
```

This page describes how Xpeccy+ reads and writes zx-state (`.szx`) files: what it takes from
each standard block, what it adds, and where. The format comes from Spectaculator. It is at
version 1.5 and is maintained by Jonathan Needle
([the specification](http://www.spectaculator.com/redirect.php?id=szx)). This page covers
only what the spec leaves open and what Xpeccy+ keeps beyond it. To learn how to save and
open a snapshot, see [Snapshots](files.md#snapshots). The code is in
`src/libxpeccy/filetypes/szx.c` (the standard blocks) and `szx_ext.c` (our own data). Where
this page and the code disagree, the code is right.

This page is for the authors of other programs. The format has no version newer than 1.5,
and machines it never named - TSConf, TurboSound FM, the ZX Spectrum Next - are now common.
If each program keeps them its own way, a snapshot can be opened only in the program that
made it. So this page describes everything Xpeccy+ writes, field by field, and another
program can read our files and write files we read. For TSConf and TurboSound FM, the last
section proposes blocks to share, so that each program does not have to invent its own.

## Two kinds of file

- **A machine the spec names** - 16K, 48K, 128K, +2, +2A, +3, Pentagon 128/512/1024,
  Scorpion - is written with its own machine id and the standard blocks, and any reader that
  knows SZX loads it. What the standard blocks have no room for (a second and third sound chip,
  the FM half, the exact raster phase, the disk controller in mid-command) goes into the
  creator block, where other readers skip it.
- **A machine it cannot name** - ZX Evolution (BaseConf, TSConf), ATM Turbo 2+, Profi,
  Phoenix, ALF - is written with machine id `0x80`. The standard blocks are still there (CPU,
  memory, AY, disks, tape), but only Xpeccy+ knows which machine to build for it, so other
  readers refuse the file. Ids 0..16 belong to the spec, and `0x80` was picked well clear of
  them.

Both kinds of file are loaded on the model they name. If you open a Pentagon file while a
128K is running, the machine first switches to a Pentagon, because the frame position in the
file means nothing on a machine with another frame. Only the user's own machine (one saved
under its own id) on the same core is left as it is. If the file records settings that the
machine does not match - ULA timings, board issue, ULA+, an AY, a Fuller Box, a Beta 128, a
Covox, a device not emulated - they are not changed. The user is told, and the load goes on.
A joystick, a mouse and a General Sound are only logged, because writers record whatever
they were set to, used or not.

## Standard blocks

In the table, Read is what Xpeccy+ takes from a block, and Written is what it puts in one.

| Block | Read | Written |
|---|---|---|
| `CRTR` | name and version; `chData` is searched for our data (below) | `Xpeccy+`, the version, our data |
| `Z80R` | all of it, see below | all of it |
| `SPCR` | border, `7FFD`, `1FFD` (`EFF7` on a Pentagon 1024), the `FE` latch | the same |
| `RAMP` | every page, compressed or not | every page, compressed |
| `AY` | chip 0's sixteen registers and the selected register | the same |
| `PLTT` | ULA+ state, when the machine has ULA+ | when it has ULA+ |
| `B128` | the WD1793 registers and the system register, see below | the same |
| `BDSK` | the image, linked or embedded | a link, or the disk as a UDI when it is carried |
| `DSK` | the image, linked or embedded (see below) | a link, or the `.dsk` when it is carried |
| `+3` | nothing: the drives are the machine's | the drive count |
| `TAPE` | the image, linked or embedded, and the block it stood at, as the tape's file numbers it | a link and the block, as the tape's file numbers it |
| `COVX` | the level | the level |
| `ROM` | a custom ROM, put in place of the machine's | the custom ROM, when one was put in |
| `GS`, `GSRP` | the General Sound's CPU, ports and RAM | the same |
| `JOY`, `KEYB`, `AMXM` | compared with the machine, never taken: they are settings | what the machine has |
| `IF1`, `MDRV`, `IF2R`, `DRUM`, `MFCE` | skipped: not emulated; the user is told | - |
| any other | skipped | - |

What the spec leaves open, and how it is read here:

- **`Z80R.dwCyclesStart`** is the machine's position in its frame, in T from the start of
  the frame interrupt. The raster, the contention phase and the floating bus are set to that
  position. A `.z80` or `.sna` cannot store this, which is why SZX is the default format. T
  is counted at the speed the CPU runs when the snapshot is taken, turbo included. Our own
  `RAY ` record (below) carries the exact dot as well.
- **`Z80R.chHoldIntReqCycles`** is what is left of the INT pulse, in T. A pulse not yet taken
  can still be taken after the load.
- **`Z80R.chFlags`**: `SUPPRESS_INTS` is "the last instruction was EI", `HALTED` the HALT
  state, `FSET` "the last instruction changed the flags" (for SCF/CCF's undocumented bits).
  `SUPPRESS_INTS` and `HALTED` exclude each other.
- **IFF1 and IFF2**: inside an NMI handler IFF1 is 0 and IFF2 1, and the RETN at its end
  enables interrupts with no EI. A reader that gates INT on IFF1 alone handles this anyway.
  A reader that keeps a separate "EI was last" flag has to set it from IFF1 *or* IFF2.
- **`Z80R.wMemPtr`** is the Z80's internal WZ register; it decides bits 3 and 5 of the flags
  after `BIT n,(HL)`.
- **`AY.chCurrentRegister`** is the byte last written to `FFFD` (port 63 of a Fuller Box,
  flag 1 in `AY.chFlags`), all eight bits. An AY or YM answers only when the upper four
  bits are 0000. Any other number deselects the chip until the next number is written, so
  writes go nowhere and a read sees the floating bus. A reader should keep the byte, not
  mask it to four bits.
- **`B128`**: the system register (`FF`) is set, not written. If it were written, its MR bit
  going high would start the RESTORE that a real WD1793 runs when it comes out of reset, and
  the saved machine had finished that long ago. The `CONNECTED` flag is ignored on reading,
  because some writers leave it clear on a Pentagon.
- **`RAMP` on a Pentagon 512/1024** numbers pages 0..31 and 0..63 the way `7FFD` and `EFF7`
  page them.
- **Links** in `TAPE`, `BDSK` and `DSK` are written as full paths in the host's own form. On
  reading, if a link does not resolve, the image is looked for beside the snapshot by its
  file name. An image already in the drive is left there, so a disk written to since then is
  not lost. In a snapshot from someone else, a link to another computer is opened only if you
  agree: the image beside the snapshot is used first, without asking. You are not asked about
  a shared folder that holds the snapshot itself, an image in use or one in Recent. A link to
  a Windows shortcut (`.lnk`) is not opened.
- **An embedded `DSK`**: the spec names `ZXSTDSKF_EMBEDDED` and `ZXSTDSKF_COMPRESSED` but
  marks them not implemented, and says only that `chData` is a file name. Xpeccy+ reads them
  the way `TAPE` uses them. With `EMBEDDED` set, `chData` is the `.dsk` file's own bytes and
  `dwUncompressedSize` its length. With `COMPRESSED` set too, the bytes are a zlib stream
  that unpacks to that length. Xpeccy+ writes an extended `.dsk` (`EXTENDED CPC DSK File`),
  packed if that makes it smaller.
- **An embedded `BDSK`** is read as the type its `chDiskType` names - TRD, SCL, FDI or UDI - and
  written as a UDI, whatever file the disk came from: a UDI keeps the whole track, sector
  layout and protection included.
- **Carried media**: an image written into the file (the tape as its file is, a Beta disk as
  a UDI, a +3 disk as a `.dsk`) still goes back in under its old name, which our `LINK`
  record keeps. A disk that was unsaved when the file was written, or whose file is gone,
  comes back unsaved, so Xpeccy+ asks you to save it. A file from someone else can name any
  file on your computer, so saving an image it carried opens the Save dialog with that name.
  Only images from your own quick saves and autosaves are saved straight back under their
  old names.
- **The tape's block** in `TAPE` is the number the tape's file gives it: every TZX block
  counts, text and group blocks too, every PZX block but `PZXT`, a WAV's 5-second pieces. A
  number on a block with no pulses puts the tape at the next one that has them. A snapshot
  saved by Xpeccy+ also keeps the block by Xpeccy+'s own count, in its `TAPE` record, and
  loading it puts the tape back at that block, on any core. An older snapshot has no such record, and the number in
  its `TAPE` block is Xpeccy+'s own count.
- **Empty drives**: if the file has no `BDSK` or `DSK` block for a drive, or no `TAPE`
  block, the drive or the tape keeps what is in it on loading, because the file says nothing
  about it. The user can keep the file's media out altogether (**Load media** on the Saves
  page), but a quick load always puts them in.

## Our data: the creator block's `chData`

Some readers report every block they do not know to the user as an error, even though the
load succeeds. So Xpeccy+ adds no blocks of its own. Its data goes in `CRTR.chData`, which
the spec gives to "the program that created the file", and which every reader skips.

```
CRTR block
  char  szCreator[32]     "Xpeccy+"
  word  chMajorVersion
  word  chMinorVersion
  chData:
    char  tag[8]          "Xpeccy+\0"
    record...             to the end of the block
```

A record is shaped like a block:

```
  dword id                four characters, like a block id
  dword len
  byte  data[len]
```

Most records are a list of named **fields**:

```
  byte  keylen
  char  key[keylen]       not terminated
  word  len
  byte  data[len]
```

A reader takes a field only if it has one of that name **and** that size. Everything else
stays as the standard blocks set it. This lets a build read a file written by an older or
newer build: a field that changed size is skipped, not misread. An unknown record is skipped
whole.

**What a field holds is Xpeccy+'s own memory layout** - the C structure the emulator runs on,
not a description of the hardware. That is fine for a snapshot that has to put the machine
back exactly, and useless to anyone else. Only `MACH`, `MAP`, `RAY`, `TS`, `FDCP`, `FM n`
and `SDCD` have a layout of their own, which is written down here (`TS  ` is fields with one
byte after them). The rest are opaque.

### Which machine: `MACH` and id `0x80`

`MACH` is always the first record:

```
  char  core[]            the core's name, zero terminated ("ZX48", "TSLab", "PentEvo"...)
  char  machine[]         the machine's id, zero terminated ("zx48", "evo-tsconf"...)
```

For a file with machine id `0x80`, Xpeccy+ builds the machine that `MACH` names. The
other records are taken only if the file's core is the running core. On another core only
the sound chips' records (`TS`, `CHPn`, `FM n`) are taken, because the ports, flags and
video mean something different there.

### The records

| Record | What it holds |
|---|---|
| `MACH` | core and machine id, above |
| `CPU ` | the Z80 beyond `Z80R`: the interrupt request and enable masks, the vector |
| `COMP` | the machine: turbo, the ear input's RC state, the floating bus's last byte, frame and line counters, the core's ports and registers, the CMOS clock, TSConf's own state |
| `MAP ` | the pager's map, 256 entries of 256 bytes each: `byte type` (RAM/ROM/none), `dword page` |
| `VID ` | the video: mode, border, flash, INT pulse, TSConf's video state and line buffer |
| `PAL ` | the palette, on a machine whose palette is its own (ATM, Evo, TSConf, Profi) |
| `RAY ` | `dword`: dots past the frame interrupt, more exact than `dwCyclesStart` |
| `TS  ` | TurboSound: mutes, status-read mode, then `byte`: the selected chip, 0..3 |
| `CHP0`..`CHP3` | each sound chip's counters, envelope, selected register and all 256 register bytes |
| `FM 0`..`FM 3` | a YM2203's FM engine, `dword len` then the bytes; see TurboSound FM |
| `BEEP` | the beeper's level and filter |
| `SAA `, `SDRV` | SAA1099, Soundrive/Covox |
| `DIF `, `FDC ` | the disk interface and its controller |
| `FDCP` | the controller's command in progress: `dword plan` (-1 none), `byte` idle/seek-end bits, `byte` selected drive, `byte` the uPD765 plans' layout, `byte` the WD1793 plans' layout |
| `FLP0`..`FLP3` | each drive: motor, head, track, position on the track, whether its disk was unsaved |
| `TRDB` | TR-DOS starting a disk with no boot file, only while it does: `byte` 1 while it reads on for the file it did not find, then for each drive that shows the boot file `byte drive`, `byte sectors`, `byte cylinder`, `dword` the sectors not yet read, `dword` those read twice, the sectors' bytes |
| `IDE `, `ATA0`, `ATA1` | the IDE interface and its two devices |
| `SMNV` | SMUC's NVRAM |
| `SDC ` | the SD card |
| `ZC  ` | a Z-Controller's SD port: `#77` as written, the byte last written to `#57`, the byte the last exchange got, the byte an `IN` reads, when the exchange going on ends |
| `GSX `, `GSCP`, `GSRX`, `GSDM` | General Sound beyond `GS`/`GSRP`: its ports, its CPU's hidden state, RAM past the spec's pages, the NeoGS's ZX-DMA |
| `TAPE` | the tape's block by our own count (taken on any core), its position inside the block, the level, the pause |
| `LINK` | a carried image's old name: `byte kind` (1 tape, 2 Beta disk, 3 +3 disk), `byte drive`, the name to the end |
| `FRGN` | a tape or disk whose name came from a file from someone else: `byte kind`, `byte drive`, as in `LINK`, and `byte 1` when that file gave no name; saving it opens the Save dialog |
| `NEXT`, `NCLK`, `RTC `, `VCLK` | the ZX Spectrum Next: see below |
| `SDCD` | the Next's SD card, named, not carried: see below |
| `ESP ` | the Next's ESP-01 module: see below; a ZX Evolution's with ZiFi fitted too |
| `ZIFI` | the ZX Evolution's ZiFi: see [TSConf](#tsconf) |

The order of reading matters in one place: the drives and the tape are mounted after the
snapshot is in, so `FLPn`, `DIF `, `TRDB` and `TAPE` wait until their images are back.

## TSConf

TSConf is a ZX Evolution configuration, so its files carry machine id `0x80` and `MACH` names
`TSLab` / `evo-tsconf`. Its state is in three records, all opaque:

- `COMP` - the `#xxAF` ports as the core keeps them (most in its register array, the DMA
  addresses in its 32-bit registers), the cache configuration and the cache's tag RAM, a DMA
  transfer in progress (source, destination, length, burst count, the word in flight), where the
  CPU and that transfer stand among the DRAM's cycles, the power-up flag, and the Evo's 256-byte
  clock RAM.
- `VID ` - the video side: graphics and tile offsets, tile and sprite pages, palette select,
  the INT line and position and the lines it moves on each frame, the values written but not
  yet taken at the start of the blanking, CRAM (512 bytes), SFILE (512 bytes), the tile map
  rows read ahead, what the line being drawn and the one before it take of the DRAM, and the line
  buffer half drawn when the snapshot was taken.
- `MAP ` - windows 1-3 exist only in the pager's map (`#11AF`..`#13AF` write it directly), so
  the map is carried as it is rather than rebuilt from ports.

With ZiFi fitted (see [ZiFi](machines.md#zifi)), two more records follow:

- `ZIFI` - the board controller's side: the API mode, which device the data register serves,
  the interrupt mask and sources, the thresholds, both pairs of FIFOs with what is in them,
  the bytes on their way from the module, and the clock its times count by.
- `ESP ` - the module itself, as for the ZX Spectrum Next below.

If a file without them is loaded with ZiFi fitted, both start as at power-on. If ZiFi is not
fitted, these records are skipped.

`RAY ` puts the raster back to the dot, which matters here: TSConf moves its INT anywhere in
the frame, and a T is a different number of dots at each of its three speeds.

## ZX Spectrum Next

A Next file carries machine id `0x80` and `MACH` names `ZXNext` / `zxnext`, or `ZXNextKS3` /
`zxnext-ks3` for the KS3. The memory is the board's SRAM in `RAMP` blocks, pages 0 to 127 on
2 MB, 0 to 63 on 1 MB and 0 to 255 on the KS3. It holds the
ROMs the firmware loaded from the card, the divMMC and Multiface memory and the RAM banks,
all where the board keeps them. A 1 MB or 2 MB file sets the memory size of the
**ZX Spectrum Next**. The rest is in records of our own, all opaque:

- `NEXT` - the board, part by part: the nextregs, the memory map and the ports, the copper
  and its program, the palettes, the sprites and their patterns, the layers and the picture
  the mixer is drawing, the DMA, the interrupt controller, the CTC, the AY and the DACs, the
  divMMC paging, the keyboard maps, both UARTs, and the SRAM behind the three banks the CPU
  sees as fast memory.
- `NCLK` - the Next's times are counted from when the machine started, in its 28 MHz clock,
  so the clock comes back with them. The record also says whether the firmware's start is
  still to come (a recording begun at power-on).
- `RTC ` - the DS1307 clock chip, its battery side too.
- `VCLK` - the video clock's fraction of a dot.
- `SDCD` - the SD card. A card is far too big to carry, but NextZXOS keeps in memory what it
  read from the card. The record names the card (an image or a folder) and the folder on the
  card where a program opened from elsewhere was put. It also holds a print of what the
  card holds, as the Next reads it. A load puts the card back in and that folder back on it,
  and says so if the card's content has changed since. A program's own card (b2) is made
  again from that System/Next, and the user's card is set aside, as it is when the program
  is opened. If an older build put a whole collection on the card (see
  [Starting programs](zx-next.md#starting-programs)), the collection goes back empty,
  because the program is in memory already.

```
  byte  flags             b0: a folder, not an image; b1: the print at the end follows;
                          b2: a program's own card - the path is System/Next, never written;
                          b3: on it, System/Next's files lie before the program's. Without it
                          the card is made as builds before 2027.2 made it
  qword old print         0 with b1; without it, a print of every directory entry, not compared
  char  path[]            zero terminated
  byte  folders           how many follow (one at a time is put on a card)
  for each:
    char  name[]          its name in the card's root, UTF-8, zero terminated
    char  host[]          where it is on the computer, UTF-8, zero terminated; the
                          program's file when it went alone (an older reader finds no
                          folder there)
  qword print             with b1: every file and folder by its name (the long one, without
                          case), a file's size and write time - not where they lie, the order
                          or the folders' times; 0 none. With b3, System/Next's files read
                          as written on 2000-01-01, and the sum of a hash of each one's
                          write time on the computer is added
```

- `ESP ` - the ESP-01 module, which runs outside the machine: its UART, boot, the command
  being received, the replies waiting to go out, the Wi-Fi and TCP settings and what its links
  hold. The record is empty if no module is fitted. The network side is not in it: after a
  load the connections are closed, and the module goes on as it does when the far end drops
  them.

`RAY ` puts the raster back to the dot, as for TSConf: the Next runs at four speeds.

## TurboSound FM

A TurboSound FM is two YM2203s behind one pair of ports. If `%11111xxx` is written to
`FFFD`, it is the board's own command, not a register number, and neither chip sees it.
Bit 0 picks the chip, bit 1 clear means that a read of `FFFD` returns the status, and bit 2
set turns the FM halves off. Any other byte goes to the selected chip.

How its state is kept:

- The standard `AY` block holds chip 0's SSG half, so any SZX reader gets the first chip's
  music, without FM.
- `TS  ` holds the command's state: which chip is selected, the status-read mode, and the
  mutes.
- `CHPn` holds each chip's SSG counters and its 256 register bytes: `0x00`..`0x0F` the SSG,
  `0x10`..`0xFE` the FM registers as last written, `0xFF` the status. The register number in
  `curReg` is all eight bits.
- `FM n` is the FM engine's own state - operator phases, envelope stages and levels, the LFO,
  both timers, the busy flag, the prescaler - in the order of the FM core Xpeccy+ uses. It is
  size-checked like a field, so a build whose engine changed skips it and keeps the registers.

The FM registers alone do not put a note back: they say what was last written, not how far each
envelope has gone. A reader that has only them can restart the notes from the registers, which
is what Xpeccy+ does if `FM n` does not fit.

## A shared block for TSConf and TurboSound FM

What follows is a proposal: Xpeccy+ does not read these blocks yet. Both blocks describe the
hardware at register level, so any emulator can write and read them, whatever its own
structures are.

### `TSFM`: TurboSound and TurboSound FM

```
  byte  chFlags           b0: FM halves fitted (YM2203s, not AYs)
                          b1: a read of FFFD returns the status
                          b2: the FM halves are switched off
  byte  chSelected        0 or 1
  for each of the two chips:
    byte  chCurrentRegister   all eight bits, as written
    byte  chAyRegs[16]        the SSG registers
    byte  chFmRegs[256]       the FM registers as last written; 0x00..0x0F unused
    byte  chPrescaler         the last of 0x2D/0x2E/0x2F written: it is set by the address alone
```

The first chip duplicates the `AY` block, which stays in the file for readers that do not know
this one. Chip-engine state (envelope phases, timers) stays in each emulator's own data, as
above.

### `TSCF`: TSConf

```
  byte  chPorts[256]      the last value written to each #nnAF port, nn = 00..FF
  byte  chLatched[13]     written since the last blank and not yet taken, in the order
                          00 01 02 03 04 05 07 17 18 40 41 44 45 (#nnAF)
  word  wLatchedMask      which of the thirteen are waiting, b0 = the first
  byte  chCram[512]
  byte  chSfile[512]
  word  wCacheTags[256]   b15 valid, page and A13..A9
  DMA in progress:
    byte  chActive
    dword dwSource, dwDestination
    word  wBurstsLeft, wWordsLeft
    word  wWordInFlight
  word  wIntPulseLeft     dots of the INT pulse still to run
  dword dwRayDots         dots past the frame interrupt
  byte  chNvram[256]      the Evo's clock RAM
```

`chPorts` is the core of the block. TSConf's registers are write-only, so the last value
written is the state. An emulator rebuilds its own decoding (pages, offsets, video mode)
from these values, as it would from the writes. Paging windows 1-3 are in `chPorts` at
`#11AF`..`#13AF`. What the ports do not hold - the palette, the sprite file, the cache, a
DMA mid-transfer - follows them. The frame position is given in dots, because a T is a
different number of dots at each of TSConf's three speeds.

The specification invites other authors to contribute to it, through
[its enquiry address](http://www.spectaculator.com/redirect.php?id=szxenquiry). A block that
both sides agree on would go there before any emulator writes it.
