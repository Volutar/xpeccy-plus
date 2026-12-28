# Tapes

```{index} tape, TAP, TZX, PZX
```

The machine has a tape recorder: it plays a tape image into the machine's EAR input, and
records what the machine saves. Xpeccy+ reads `.tap`, `.tzx`, `.pzx` and `.wav` tapes and
saves `.tap` and `.wav`. A `.pzx` gives the level of every pulse, high or low, as the tape
had it: a loader that tells them apart loads from it as from the real tape.

## Putting a tape in

```{index} tape; opening
```

Open a tape like any other file: with **File > Open...**, by dropping it onto the window, or
from **Recent** or **Favorites**. Run resets the machine and loads the tape. Mount only puts
it in (see [Run a program](getting-started.md#run-a-program)).

The **Tape Player** has its own {icon}`fileopen` open button. A tape opened there is only
mounted, and Xpeccy+ never switches to another machine for it.

## The Tape Player

```{index} Tape Player, Playback speed
```

![The Tape Player](images/tape-player.png)

**Media > Tape Player** opens the player. So do the {icon}`tape` toolbar button and a click
on the tape in the status bar. The hotkey is F6 (Modern).

At the top:

- the name of the tape file. Its arrow lists the other sides of the tape beside it, so you
  can put one in
  (see [The other sides beside an image](files.md#the-other-sides-beside-an-image));
- {icon}`fileopen` **Open a tape image** - puts a tape in, mounted;
- {icon}`floppy` **Save the tape to a file** - see [Saving a tape](#saving-a-tape);
- {icon}`wav` **Export the tape as a WAV recording** - see [Export to WAV](#export-to-wav);
- **Playback speed** - how fast the tape plays, from 95% to 105% of normal. A few tapes
  made on machines with an unusual clock load only if you move the speed a step up or
  down.

At the right are three switches, described below: **Auto play / stop**, **Rewind at end** and
**Fast loading**.

In the middle is the list of the blocks on the tape, with buttons beside it. Under the list
a bar shows how much of the whole tape has played: in percent, and as the time played and the
length of the tape. How far the tape is into the current block is shown in the
[status bar](#the-tape-in-the-status-bar).

At the bottom are the buttons of the deck: {icon}`tape-rec` **Record**,
{icon}`tape-play` **Play**, {icon}`tape-rewind` **Rewind to the start**,
{icon}`tape-stop` **Stop** and {icon}`tape-eject` **Eject the tape**. You cannot eject or
rewind a tape while it plays. Next come {icon}`tape-prev` **Previous tape of the set** and
{icon}`tape-next` **Next tape of the set**, which put in the other sides. They are gray if
the tape has none (see
[The other sides beside an image](files.md#the-other-sides-beside-an-image)). The last
button, {icon}`tape-autorev` **Autoreverse**, is the **Next tape of a set** switch,
described below.

The window title says **Tape Player - modified** if blocks have been recorded, moved or
deleted since the tape was opened or saved.

## The block list

```{index} tape; blocks, tape; stop at a block
```

Each row is one block of the tape:

| Column | What it shows |
|---|---|
| {icon}`stop` | a box to stop the tape at this block |
| **Start** | where the block starts, as time from the beginning of the tape |
| **Length** | how long the block plays |
| **Size** | bytes in the block |
| **Content** | the name in the header, in bold, or the kind of block in italics: *program*, *code*, *number array*, *character array*, *header*, *data*, or *custom* for a signal that is not bytes |
| **Info** | what the header says, such as `PROGRAM LINE 10` or `CODE 32768,6912`, or the text a TZX or PZX gives the block |

The times are for normal speed, whatever **Playback speed** is set to.

The block the tape is at is marked, and the list keeps it in view as the tape plays.

Double-click a block to wind the tape to its start.

Tick the box in the first column to stop the tape when it reaches that block. Some tapes
mark such stops themselves. The **Info** column then says **stop the tape**, or
**stops the tape on a 48K**.

The buttons beside the list work on the selected block:

- {icon}`fdd_disk` **Copy the block to a disk as a TR-DOS file** - opens a menu of the
  drives (see [Copying a block to a disk](#copying-a-block-to-a-disk));
- {icon}`arrow-up` **Move the block up**, {icon}`arrow-down` **Move the block down**;
- {icon}`cancel` **Delete the block**.

## Playing

```{index} tape; playing, Auto play / stop, Rewind at end, Tape Rewind to Start
```

{icon}`tape-play` **Play** starts the tape, {icon}`tape-stop` **Stop** stops it.
**Media > Tape Play/Stop** and the status bar's right-click menu do the same.

**Auto play / stop** lets the machine start and stop the tape. The tape starts when a
program reads the tape the way a loader does, and stops when the loader stops reading,
between blocks and at the end. A program that only reads the keyboard never starts it. A
game that has loaded and waits for a key stops the tape too, even if the tape still has a
long pause to play.

If a program loads through the ROM's loading routine and the next block cannot be the one
it asks for, the tape winds on to the block it asks for, as you would wind a deck on to
side B. For this, **Auto play / stop** or **Flash loading** must be on.

If you press **Stop**, this overrides **Auto play / stop**: the tape stays stopped until
you press **Play**, rewind it, or put another tape in.

**Rewind at end**: when a tape that has played to its end is needed again, it goes back:

- on the next **Play**, to the beginning;
- when a program loads through the ROM's loading routine, to the first block that fits
  what it loads - a multi-load game that asks for side B gets side B's block;
- with **Auto play / stop** on, to the beginning when a program's own loader reads the tape
  again, and the tape plays. A game that loads its level after every game over finds it each
  time, however many times the tape goes round.

A tape that is one of a set (see
[The other sides beside an image](files.md#the-other-sides-beside-an-image)) goes on to
the next tape instead. When a program's own loader reads it again at its end, or a load
through the ROM asks for a block that is not on it, the next tape of the set goes in at its
start and plays - side A, side B, then side A again - and the screen shows `tape: side B`.
A game whose levels are on side B gets them after side A without you touching the deck.
**Play** still rewinds the tape that is in, as above. A tape you have recorded on also stays
in and rewinds: it would have to be saved before another tape goes in.
With {icon}`tape-autorev` **Autoreverse** not pressed (**Next tape of a set** off in Options,
see [Machine page](options-machine.md)), the tape that is in rewinds instead, as a lone
tape does. Use this for a game that loads its levels again and again from side B and needs
side A only to start, or for a game that goes wrong if it is given side A again. You can
still change the side by hand with the buttons beside it and Shift+F3.

With this switch off, the tape stays at its end until you rewind it. Turn it off for a game
that asks you to turn the tape over; otherwise the game gets the same side again. The
switch is on by default.

The **Tape Rewind to Start** hotkey winds the tape back without opening the window:
Shift+F4 (Modern).

## Fast loading

```{index} Fast loading, tape; fast loading, Flash loading, Edge detection
```

**Fast loading** runs the machine at full speed while a loader reads the tape. The sound
is off, and the picture is updated only as many times a second as **Fast Mode render**
sets (see [Fast Mode](time.md#fast-mode)). When the loading is
over, the machine goes back to the moment the loader finished, so the program starts at
normal speed. [Tape loading by itself](tape-loading.md) explains how a loader is
recognized and what each switch does with it.

Two more settings refine it. They are on the **Machine: Tape** sheet of **Options** (see
[Machine: Tape](options-machine.md#machine-tape)), and work only with **Fast loading** on:

- **Flash loading** - blocks read by the ROM's loading routine, or by a copy of it inside
  a program, go straight into memory without the tape playing. A SAVE through the ROM
  goes straight onto the tape the same way.
- **Edge detection** - a loader waiting for the next pulse gets it at once. This is
  faster, but not exact: the rest of the machine does not move on while the loader waits.

Fast loading itself does not change how the loader runs, so a tape that loads at normal
speed loads this way too, turbo loaders included. Edge detection is not exact: if a tape
fails to load with it, switch **Edge detection** off.

## Recording

```{index} tape; recording
```

{icon}`tape-rec` **Record** starts recording: what the machine saves goes onto the tape
as new blocks, after the last one. {icon}`tape-stop` **Stop** ends the recording.
**Media > Tape Record/Stop** does the same. Both work even if no tape is in: then the
recording makes a new tape.

With **Fast loading** and **Flash loading** on, a SAVE through the ROM needs no recording:
its blocks go onto the tape at once.

## Saving a tape

```{index} tape; saving
```

{icon}`floppy` **Save the tape to a file** in the **Tape Player** writes the tape over
its own file. If the tape has no file yet, such as a tape you have just recorded, it asks
for a file name.

Xpeccy+ does not write TZX or PZX, and a `.wav` is a recording rather than a tape file. So
for a tape opened from a `.tzx`, a `.pzx` or a `.wav`, it asks for a new name instead, to
save the tape as `.tap`. Only a tape of standard blocks can become a `.tap`. Export any other
tape as a WAV recording (see below).

As with a disk, Xpeccy+ asks about a changed tape before you eject it or open another
tape, and when the emulator closes: **Tape: game.tap has been changed. Do you
want to save it?**

With **Save changes automatically** on the **File types** page of **Options**, a
changed `.tap` is saved to its file by itself. A block being recorded is saved when it ends. A tape
with blocks a `.tap` cannot hold, or one of another format, is asked about as usual. See
[Saving by itself](disks.md#saving-by-itself).

## WAV files

```{index} WAV, tape; WAV files
```

A `.wav` file opens as a tape. Standard blocks in it are decoded into bytes, so they show
in the block list with their names and can be flash loaded. Anything else stays as the
recorded signal and plays as it is. The file can be 8, 16, 24 or 32 bit, or 32-bit float, with
up to 8 channels, at 4000 to 192000 Hz.

### Export to WAV

```{index} Export Tape to WAV, WAV; export
```

{icon}`wav` **Export the tape as a WAV recording** opens **Export Tape to WAV**:

- **Sample rate** - **Auto** picks a rate to fit the shortest pulse on the tape and shows
  that rate. You can also pick 44100, 48000, 96000 or 192000 Hz.
- **Sample size** - **16 bit**, or **8 bit** for half the file size.
- **Level** - the recording level, in percent of full scale.
- **Lead-in** - silence before the first block, in ms.
- **Tail** - silence after the last block, in ms.

The line below shows the number of blocks, the playing time and about how big the file
will be. **OK** asks for the file name. The settings are kept, and **WAV recording,
export** in **File > Save...** uses them too.

## Copying a block to a disk

```{index} tape; copying to a disk
```

{icon}`fdd_disk` **Copy the block to a disk as a TR-DOS file** opens a menu of drives,
**Drive A** to **Drive D**. The selected block goes to that drive's disk as a TR-DOS file:

- a header and the data block after it become a program (`B`) or code (`C`) file named as
  in the header;
- a data block with a header before it is copied the same way;
- a data block with no header becomes a code file called `FILE`.

Only standard blocks can be copied. If the drive has no disk, it gets a new, formatted one.
A disk that is not a TR-DOS disk is formatted if you agree. To copy files the other way,
from a disk to the tape, use the **Disk Manager**
(see [Disk Manager](disks.md#disk-manager)).

## The tape in the status bar

```{index} tape; indicator
```

The status bar shows the tape's {icon}`tapeGreen` light, the block being played and how far
the tape is through it. A right-click gives the commands of the deck (see
[Status bar](main-window.md#status-bar)). When no tape is in, the light stays, dimmed, and
a click on it opens the **Tape Player**.

If the status bar is hidden, a cassette over the picture blinks while the tape plays (green)
or records (red). You turn this sign on and off with **Tape** under
**Configure indicators** on the **Appearance** page of **Options**.
