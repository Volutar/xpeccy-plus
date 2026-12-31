# File menu

```{index} File menu
```

Xpeccy+ opens snapshots, tapes, disks, cartridges, RZX recordings and ZX screens, and saves
snapshots, tapes and disks. The **File** menu opens and saves them and keeps the quick
saves. Tapes and disks have pages of their own under the **Media** menu:
[Tapes](tapes.md) and [Floppy disks](disks.md). You set which machine a file runs on in the
[File types page](options-file-types.md).

## File formats

```{index} file format, TAP, TZX, PZX, WAV, TRD, SCL, UDI, DSK, HFE, TD0, FDI, IMA, IMG, Hobeta, SCR, cartridge; file
```

| Kind | Files | Open | Save |
|---|---|---|---|
| Snapshot | `.szx` | yes | yes |
| | `.z80` | yes | 48K, 128K, +2, +2A, +3, Pentagon, Scorpion |
| | `.sna` | yes | yes, every machine but the ZX Spectrum Next |
| | `.spg` (ZX Evolution TSConf) | yes | no |
| | `.nex`, `.snx` (ZX Spectrum Next) | yes | no |
| Tape | `.tap` | yes | yes |
| | `.tzx`, `.pzx` | yes | no |
| | `.wav` | yes | yes |
| Disk | `.trd`, `.scl`, `.udi`, `.dsk`, `.hfe` | yes | yes |
| | `.td0`, `.fdi`, `.ima`, `.img` | yes | no |
| TR-DOS file | Hobeta (`.$B`, `.$C` and so on) | yes, onto a disk | no |
| Any file | **RAW file to disk** | yes, onto disk A | no |
| Cartridge | `.rom`, `.bin` | yes | no |
| Recording | `.rzx` | yes | from the **Capture** menu |
| Screen | `.scr`, a Hobeta screen (`.$C`), `.atr`, `.img` of 13824 bytes, `.gsc`, `.ch$`, `.mlt`, `.mc` | yes, shown over the machine: see [Screens](#screens) | as a screenshot |
| Cheats | `.pok` | yes, into the [Cheats](cheats.md) window | no |
| Archive | `.zip`, `.gz`, `.7z` | yes, an image in it: see [Images in archives](#images-in-archives) | no |

On Windows, the open and save dialogs do not show a shortcut (`.lnk`) or a link that leads to a
file on another computer, unless it leads to a shared folder that holds an image in use or one in
**Recent**. A shortcut that cannot be read or does not say where it leads is not shown either.

The same goes for the files Xpeccy+ finds by itself beside an image: other sides, labels,
gamepad bindings and cheats. If one is a link to another computer, it is not used, unless it
leads to such a shared folder or to the one the image is on.

A Hobeta file opens as a TR-DOS file on a disk, in drive A or in the drive you pick among
the file types of the open dialog. If that drive has no disk, it first gets a new, formatted
one. A Hobeta screen (a `C` file of 6912 bytes) opens as a screen, unless you pick **Disk**
in the open dialog.

```{index} RAW file to disk
```

**RAW file to disk** is one of the file types in the open dialog. It writes any file onto
the disk in drive A as a TR-DOS file, in parts if the file is long.

For screenshots, video and sound files, see [Capture menu](capture.md).

### Screens

```{index} SCR; open, screen file
```

A screen file is shown over the machine, and the machine stops while it is shown. The
picture is drawn the way the machine draws its own screen: with its border, through the
shader, at the size and border size that are set. A shader's motion goes on over it, such
as noise or the crawl of a 48K's color pattern.

To close it, press Esc, or right-click the picture and choose **Close Picture**. The machine goes
on from where it stopped, with its memory, colors and border as they were.

| Size | What it holds |
|---|---|
| 6912 bytes | the picture and its colors |
| 6144 bytes | the picture alone: black on white |
| 6976 bytes | the picture and a ULA+ palette |

A ULA+ palette shows on every machine, whether **ULA plus** is on or not. FLASH blinks.

Pictures that the ULA cannot show by itself open too:

| File | What it holds |
|---|---|
| `.atr`, 768 bytes | attributes alone, over a checkerboard |
| `.img`, `.gsc` or `.scr`, 13824 bytes | gigascreen: two screens, whose colors are mixed with no flicker |
| `.scr`, 12288 bytes | the Timex mode, 8x1 attributes |
| `.mlt`, `.mc`, 12288 bytes | 8x1 multicolor |
| `.ch$` | chr$, up to 32 by 24 characters |

The border takes the color that most of the picture's edge has, leaving BRIGHT out. With a
ULA+ palette, it takes the border color nearest to that.

While the picture is shown, you can take screenshots, change the size or the volume, go
fullscreen or switch the shader. An SCR or Hobeta screenshot saves the screen shown, but not a
picture that the ULA cannot show. A hotkey that changes the machine, such as Reset, Open,
Quick Load, Pause or the Debugger, first ends the picture. A mouse gesture set for such an
action does nothing while the picture is shown. A reset or a switch to another machine ends
the picture too.

A screen never switches the machine, and it does not count as the game: the window title,
pads, cheats and saves stay with the game that was in. The screen goes on the **Recent**
list, but **Reload** still opens the game. The screen shows on every machine, whatever
video mode the machine is in: the picture is drawn as a plain ZX screen, without the
machine's own modes and layers. A screen cannot be shown while a disk is being read or
written, and a message says so. A screen named on the command line shows before the
machine starts, and the machine starts when you close the picture.

## Opening a file

```{index} Open, Recent, Reload
```

**File > Open...** opens Xpeccy+'s file dialog. You can also drop a file onto the
window, pick one from **File > Recent** or from **Favorites**, or name it on the command
line. [Run a program](getting-started.md#run-a-program) explains whether a tape or a disk
is run or only mounted.

To choose Run or Mount for one file only, hold Shift while you drop it, or while you click
**Open** in the open dialog. A small menu then asks: **Run** or **Mount**.

**File > Recent** lists the last 10 files you opened, newest first. Click a file to open it,
or press its number: **1** to **9**, and **0** for the tenth. Hold the mouse over an item
to see where the file is. If a file no longer exists, a message says so, and the file is
taken off the list. If Xpeccy+ does not know the file's type, the message says
**Unknown file type**, and the file does not go on the list.
**Clear** empties the list. If a file's game has saves, the file has an arrow. Hold the
mouse over it to see the game's saves, newest first, and click one to load it (see
[Quick saves](#quick-saves)). On macOS this menu also starts with **Open**, which opens the
file.

The **Recent Files** hotkey opens the list over the picture, so you can open a file with
two keys: the hotkey, then the file's number. The hotkey has no key at first. You can set
one on the [Hotkeys page](hotkeys.md).

**File > Reload** opens the last file again, the way it was opened: into the same drive,
run or mounted. After you load a quick save, it opens the game that the window title names,
on the machine the save is on. If you loaded a labels file in the Debugger, it reads that
file again too.

```{index} Auto-load labels, labels file
```

If **Auto-load labels** is ticked on the **Debugger** page of **Options**, opening a file
also loads a `.labels` file with the same name from the same folder, if there is one. The
labels file may hold marks, comments and breakpoints (see
[Label files](debugger-code.md#label-files)). A disk opened into drive B, C or D does not
load labels.

### Images in archives

```{index} archive, ZIP, 7z, gz, Open from Archive
```

A snapshot, tape or disk packed in a `.zip`, `.gz` or `.7z` archive opens as if it were not
packed. Open the archive, drop it onto the window, pick it from **Recent** or name it on
the command line. You do not need an archiver.

Xpeccy+ offers only the images of the kind you are opening: **Disk** in the open dialog
offers the disks in the archive, and the Tape Player's **Open** offers its tapes. Text
files, pictures, cheats and the `SCRSHOT`, `INFO` and `POKES` folders of an archive are left
out. A screen opens from an archive only if there is no other image in it. **Screen** in
the open dialog offers every screen in the archive, including those in `SCRSHOT`.

![Open from Archive](images/open-archive.png)

If an archive has one image, that image opens at once. If it has several,
**Open from Archive** lists them with their kind and size, with the first one selected:
Side A before Side B, Part 2 before Part 10. From the command line, the first one opens
without asking.

The window title, **Recent**, **Favorites** and **Reload** show the image's name with its
archive, such as `game.zip > Side B.tzx`, and open that image again. If a disk or a tape
comes from an archive with several images of its kind, the drive's menu and the tape menu
list them under **Open...** while it is in. The one that is in is marked; pick another to
put it in.

Xpeccy+ never writes into an archive. A changed disk from an archive is saved as a file of
its own: the save dialog offers the image's name in the archive's folder. Xpeccy+ also
looks for a `.labels` file in that folder, named after the image.

Xpeccy+ does not open an encrypted archive, a ZIP64 archive, an archive split into parts,
or an image that unpacks to more than 256 MB. A message says why.

### The other sides beside an image

```{index} side, multi-part tape, multi-disk program
```

A game on two sides, or on several tapes or disks, usually comes as several files in one
folder. While a tape or a disk is in, the tape menu and the drive's menu list the other
files of its set under **Open...**. The one that is in is marked; pick another to put it
in. If there are more than eight, they go into a submenu named after the folder. The same
list drops down from the file's name at the top of the **Tape Player** and of each drive's
page in the **Disk Manager**.

The drives share a set. If drive B is empty, or its disk has no set of its own, it lists
the set of the disk in drive A, so you can put the program's second disk into B with one
click. A disk that is in another drive is shown with that drive's letter, and you cannot
pick it. While the tape plays, you cannot pick its other sides either, because the tape
cannot be ejected.

A side you pick from the list is still the same game. The quick saves still go into its
folder, and its gamepad bindings and its cheat file stay, just as when the next tape of a
set goes in by itself (see [Tapes](tapes.md)). The side goes in while the machine runs,
with no pause in the picture or the sound.

```{index} Next Tape or Disk, Previous Tape or Disk, side; changing by a key
```

**Media > Next Tape** or **Next Disk** (Shift+F3) puts in the next side without a menu:
side B after side A, disk 3 after disk 2, and the first after the last. **Previous Tape**
or **Previous Disk** goes the other way and has no key at first (see [Hotkeys](hotkeys.md),
where these commands are **Next Tape or Disk** and **Previous Tape or Disk**). The command
works on the tape or the drive that the program used last, the one the window title names,
and keeps to it while you press it again. Before the program has used either, it works on
the tape if the tape is one of a set, and otherwise on drive A. The menu item shows which
one it is (**Next Tape/Disk** while nothing is in it), and it is grayed out if there is no
other side to put in. A playing tape is stopped first. A disk that is in another drive is
skipped. The screen shows what went in, such as `drive A: side B`, or `no other tape`,
`no other disk`. If one side has several files, such as `Side A` and `Side A [a]`, the one
with the same notes in brackets goes in. Some archives hold several images whose names make
no set, such as `BR_MHM1.TRD` and `BR_MHM2.TRD`. For an image from such an archive, the
command steps through the archive's list, in the order its menu shows. When the next tape
of a set goes in by itself, it still follows the names. The {icon}`tape-prev`
{icon}`tape-next` buttons of the **Tape Player** and of each drive in the **Disk Manager**
do the same for the tape or that drive.

Xpeccy+ finds the set by the names: files named the same except for the side or the part,
such as `Game (Side A).tzx` and `Game (Side B).tzx`, `Game - Side 1.tzx`, `game_a.tap` and
`game_b.tap`, `Game (Tape 1 of 2).tzx`, `Game - Disk 2.trd`. A number alone does not make a
part: `Dizzy 2` and `Dizzy 3` are two games. A game with its level tape beside it is a set
too, with the names some game collections give them: `Game` and `Game - Levels`, `Game - The Game`
and `Game - Level Data`. The game comes first. Notes in square brackets, such as `[a]` or
`[SpeedLock 4]`, may differ from side to side. A `.tap` side goes with a `.tzx` one if
there is no other. An archive beside the file counts if it holds one image of that kind,
such as `Game (Side B).tzx.zip`. A tape or disk from an archive that holds several images
lists that archive's images instead, as described above.

### The file dialog

```{index} file dialog
```

All opening and saving goes through Xpeccy+'s own file dialog, the same on every
system. It opens in the folder you used last, at the size you left it. It also keeps the
width you give the list of places on the left by dragging it.

The list of file types at the bottom is more than a filter: the type you pick decides what
the file is opened as. **Disk** puts a disk into drive A, **RAW file to disk** writes any
file onto disk A, and with **All files** the file's extension decides. A drive's own
**Open...** (**Media > Floppy Drives**) puts the disk into that drive.

## Online library

```{index} Online Library, ZXDB, ZXArt, Spectrum Computing, download; game, search; game
```

![The Online Library window](images/library.png)

1. Where and what to look for, and which types and machines to show.
2. The programs found, the best match first.
3. The files of the selected program.

**File > Online Library** finds a game, a demo or another program and opens it from the
internet. Type a part of its title, an author, a publisher or a year, or several of them:
`ocean 1987` shows what Ocean published in 1987. Accents and punctuation do not matter. With
nothing typed, the window lists every program, those with the most votes first. Click a
column's heading to sort by it.

A program often has several files: a tape, a disk, versions for the 48K and the 128K, later
releases. The one to try first is on top and already selected. **Release** names the publisher
and the year of a later release, and **Note** says how the file differs.

On the right are the program's screens: the loading screen first, then the opening screen and the
game itself. A taller window shows more of them at once. If there are more than fit, click the
arrows below them or turn the mouse wheel over them. Some programs have no picture at all.
Double-click a picture that comes from a `.scr` file to show it on the machine's own screen: see
[Screens](#screens). When you close it with Esc or from the right-click menu, the window
comes back as you left it. To do without pictures, clear **Show screens**.

Press Enter, double-click a row or click **Open**. Xpeccy+ downloads the file and opens it as
**File > Open** does. A downloaded file stays in the `library` folder of the settings folder, so
the next time it opens with no network. You can delete that folder, but gamepad settings you
saved for these games are in it too.

**Web Page** opens the program's page on Spectrum Computing in the browser, with its
instructions, inlays and advertisements. **Map** opens the game's map on
[maps.speccy.cz](https://maps.speccy.cz). It is gray for a program with no map there.

The list comes with Xpeccy+. It is made from [ZXDB](https://github.com/zxdb/ZXDB), and the line
at the bottom of the window shows its date. Once a week, when you open the window, Xpeccy+
checks GitHub for a newer list and downloads it if there is one. You see the new list the next
time you open the window. **Update** checks at once and shows it right away. If you turned off
the check for updates of Xpeccy+ itself, only **Update** checks.

The files are on [Spectrum Computing](https://spectrumcomputing.co.uk). The search runs on your
computer. The site gets a request for the file you open and, unless you turn the pictures off,
for the screens of the selected program. It also gets one for a game's cheats, the first
time you open the [Cheats](cheats.md#cheats-for-known-games) window for a game Xpeccy+ knows. A
search selects the first program it finds. Programs whose owners do not allow downloads, those
still on sale, and compilations with any of them are not in the list.

The window has no hotkey until you give it one on the **Hotkeys** page of **Options**.

### ZXArt

```{index} ZXArt; Online Library, demo; download, zxart.ee
```

The first box of the window picks the source: ZXDB, described above, or
[ZXArt](https://zxart.ee), with 58,000 programs, new demos among them. The window opens with the
source you used last.

Search as in ZXDB, by title, group, publisher or year. With nothing typed, the programs rated best
on ZXArt are first. When you select a program, Xpeccy+ asks the site for its files, its screens
unless you turned them off, and what is said about it: who made it, its place at a demo party, a
description. Some of these texts are only in Russian. If a text does not fit under the screens,
point at it to read more. A program that the site does not give out, such as one still on sale, is
in the list too, but **Open** is off. To vote for a program or comment on it, click **Web Page** and
log in there.

This list comes with Xpeccy+ too. Once a day, when you open the window with ZXArt picked, Xpeccy+
asks the site for the programs added since. **Update** asks at once. If you turned off the check
for updates of Xpeccy+ itself, only **Update** asks.

Changes to older programs come with a new version of Xpeccy+. To get them sooner, click
**Download again**: it downloads the whole list again, about 2 MB in 3 to 4 minutes. You can use the
window meanwhile, or close it. If you stop the download, your list stays as it was, and the next
time it starts from the beginning.

The updated list is in `zxart.txt.gz` in the settings folder. You can delete it.

## Slide show

```{index} Slide Show, ZXArt; pictures, picture; slide show, demo art, music; slide show
```

![The Slide Show window](images/slideshow.png)

**File > Slide Show** shows the pictures of [ZXArt](https://zxart.ee) one after another. Choose the
lowest rating, the years, an author and the order, and how long each picture stays. For an author,
type a part of the name and pick one from the list that opens. The window says how many
pictures there are. Click **Start**.

The pictures are shown as [screens](#screens) are: over the machine, which stops for that time, with
the border, the shader and the size that are set. With **Show names** on, each picture's name,
author and year stay at the bottom of the window while it is shown, and those of a tune appear as
it starts. The [Console](tools.md#console) keeps the names of all the pictures and tunes, with
**Show names** off too.

**Music** plays random tunes of ZXArt, one after another, at the volume of the emulator: the
best rated, those of the demoscene or from games, for the AY, the beeper, or for rarer sound
hardware. A tune goes on as the pictures change, and while the show is paused. The tunes are
downloaded as they play, up to 100 MB an hour, and are not kept.

| Key | Gamepad | What it does |
|---|---|---|
| Right, Left | right, left | the next picture, the one before |
| Down | down | another tune, if there is music |
| Space, or the **Pause** hotkey | the first button | pauses the show or resumes it |
| Enter | | opens the picture's page on ZXArt, where you can vote and comment, and pauses the show |
| Esc | the second button | ends the show |

**End Slide Show** in the right-click menu ends the show too. If one of these keys is also a
hotkey of yours, it works as the hotkey, except Esc, which always ends the show. As the show ends,
the machine goes on from where it stopped.

The pictures you have seen stay in the `library` folder of the settings folder, about 7 KB each. If
the site does not answer, the show goes on with them. A few kinds of pictures are skipped: those made
for other machines, such as the SAM Coupe or the ZX Evolution, and those larger than the screen.

The site gets a request for a list of pictures and one for each picture you have not seen yet, and
two for each tune. In netplay, a guest cannot start the show.

## Saving

```{index} Save, snapshot; saving, tape; saving, disk; saving
```

**File > Save...** saves a snapshot, the tape or a disk. The file types in the dialog show
what is saved: **SZX snapshot**, **SNA snapshot**, **Z80 snapshot**, **Tape** if a tape is
in, and **Disk A** to **Disk D** for each drive with a disk. Only the
[snapshot formats](#snapshots) that the machine can be saved in are listed.

The file gets the extension of the type you pick: `.szx`, `.sna`, `.z80`, `.tap` or `.trd`.
For another disk format, type its extension. You can type a snapshot's extension too, with
any of the snapshot types picked. The dialog remembers the format of your last snapshot
until you close the emulator. After a restart it is SZX again, because the others keep less.

If a tape or a disk is in, there are two SZX types. **SZX snapshot with tape and disks**
puts the images inside the `.szx`. **SZX snapshot** only stores their names. The dialog
remembers which of the two you picked last. The first time, Xpeccy+ asks once which one you
want, unless you pick one of them yourself. You can change the answer
later on the [Saves page](options-saves.md) of **Options**.

**WAV recording, export** writes the tape as sound (see
[Export to WAV](tapes.md#export-to-wav)). It is a copy, not the tape's own file, so the
tape still counts as changed after the export.

If a file cannot be saved, a message says why: for example, a tape has blocks that a
`.tap` cannot hold, or a disk that is not TR-DOS is saved as `.trd`.

```{index} Save Changed Disks
```

**File > Save Changed Disks** saves every disk that was written to, each to its own file.
It asks about each disk first: **Yes**, **No** or **Cancel**. Xpeccy+ asks the same
question about a changed disk or tape when you close the emulator, eject the disk or tape,
or put another one in. **Cancel** keeps the disk or tape where it is, and keeps the emulator
open.

## Snapshots

```{index} snapshot, SZX
```

```{index} see: save state; snapshot
```

A snapshot is the whole machine at one moment. Opening one puts the machine back to that
moment, and it runs on from there.

**SZX** is the format to use. A `.szx` saved by Xpeccy+ keeps everything: memory, the
processor, the sound chips, the disk controller, the tape position, and the exact point in
the frame. It also records the machine it was taken on, and the file names of the tape and
the disks. If you save it as **SZX snapshot with tape and disks**, it carries the images too,
as they were at that moment: the tape, the TR-DOS disks and the +3 disks. A tape that was
recorded onto, or one over 4 MB (a long WAV), is stored by its name only.

When you open an SZX, its tape and disks go back in, from where they were or from the
snapshot's own folder. The tape is wound to the block it was at, in an SZX from another
emulator too. A disk that is already in its drive is left as it is, so what was written to it
since is not lost. If the snapshot had a drive empty, or had no tape, that drive or the tape
stays as it is. **Load media** on the [Saves page](options-saves.md) can leave all media as
they are. Images that a snapshot carries inside it go back in under their old names. If the
snapshot gives an image no name, it gets the snapshot's, such as `game-a.trd`, and **Save**
asks where to put it.

A disk carried in a snapshot goes back to its file only when you save it. If it had unsaved
changes when the snapshot was taken, or its file is no longer there, it counts as changed.
Xpeccy+ then asks to save it when you close the emulator, eject the disk or put another
one in. A snapshot from someone else can name any file on your computer, so when you save
its disk or tape, the Save dialog opens with the old name and you choose where it goes. The
Save dialog also opens for a disk whose file is gone. Only disks and tapes from your own
quick saves and autosaves are saved straight back to their files.

An SZX opens on exactly the model it names. If that model is not one of the built-in
machines, it opens on the nearest one. If the snapshot was taken with something the
machine does not have - other ULA timings, ULA+, an AY, a Fuller Box, a disk interface,
a device that is not emulated - a warning lists what is missing. The machine's settings
are not changed to match.

[SZX snapshots](szx.md) describes what an SZX holds and how Xpeccy+ reads it.

```{index} Z80, SNA
```

**Z80** and **SNA** are older formats that many programs read. They keep less:

- `.z80` can be saved only on a 48K, 128K, +2, +2A, +3, Pentagon or Scorpion. It keeps the
  first 128K of memory (256K on a Scorpion), but not whether TR-DOS is paged in.
- `.sna` has no place for the point in the frame. A running machine is saved at the next
  interrupt, which is where loading puts it back. If that cannot be done, the message
  **SNA has no frame position. Use SZX** appears. It keeps 48K or 128K of memory.

A `.z80` opens on the model it names, as an SZX does. A `.sna` names only 48K or 128K and
opens on any machine that can run it: a 48K one anywhere, a 128K one on anything but a 48K.
On the [File types page](options-file-types.md) you set this for each format, and the page
also says when a snapshot needs its own ROM.

```{index} SPG
```

**SPG** is a ZX Evolution (TSConf) format. Xpeccy+ can open it but not save it, and only on
that machine. Wild Commander cannot start an SPG whose resident address is below `#4000`.
Xpeccy+ starts it, but shows **WARNING: this SPG will not start from Wild Commander**.

```{index} NEX, SNX
```

**NEX** programs and **SNX** snapshots need the ZX Spectrum Next. The Next starts them
through NextZXOS, from a card of their own. It starts `.sna` snapshots the same way, and a
`.z80` too if **Auto** does not switch it to the model it names: see
[Starting programs](zx-next.md#starting-programs). The Next's own state is saved as `.szx`:
a `.sna` or `.z80` has no room for it, and a `.nex` holds a program, not a running machine.
See [Snapshots](zx-next.md#snapshots).

## Quick saves

```{index} Quick Save, Quick Load, Undo Quick Load, Quick Saves, snapshot; quick save
```

**File > Quick Save** (F5) saves the machine as it is now into the folder of the game that
is running. That game is the image you opened last (into drive A, as a tape or as a
snapshot), or the tape or the disk in drive A that has started since, for example a disk
run from TR-DOS. A disk in drive B does not count, and neither does another side of the
game picked from its list. Each game keeps the last 20 quick saves. Past that number, a new
save deletes the oldest. Xpeccy+ knows the game by its contents, so the same game shares
its saves whether you open it from an archive, as a plain file or from another folder. If
no game is open, or the game's tape or disk has been taken out, the saves go to the folder
of the machine instead.

A reset, a hard reset or a switch to another machine ends the game. Until a tape or a disk
starts again, the saves go to the folder of the machine, and the window title names no
image. The reset that starts an image you open is part of the start. Loading a save brings
back the game it was taken in, so the quick saves after it go to that game's folder.
[What a quick save keeps](quick-saves-inside.md) explains how the game is found and what a
save carries.

**File > Quick Load** (F9) puts back the game's newest quick save, on the machine it was
taken on. **File > Quick Saves** lists the game's saves, newest first, with the time each
one was taken. Hold the mouse over a save to see its picture, and click it to load it.
**Show Saves Folder** opens the game's folder.

![The Quick Saves menu](images/menu-quick-saves.png)

A save takes the tape and the disks with it. Loading it puts them back as they were
when it was taken: the tape at its place, and a disk with whatever the game had written to
it by then. So a save still loads after the image or its archive was moved or deleted.

**File > Undo Quick Load** (Ctrl+F9) takes back the last quick load and returns to where you
were, the tape and the disks too. Use it again to redo the quick load.

A save of the ZX Spectrum Next does not take its SD card with it, only its name: see
[Snapshots](zx-next.md#snapshots).

### Autosaves

```{index} autosave, Resume Last Session
```

When Xpeccy+ closes, it saves the machine. **File > Resume Last Session** brings that
back: the machine, the game and its media. If you hold the pointer on the item, it shows
the save it will load: its picture, the game and the time. Clicking the picture loads the
save too. To start where you left off every time, choose **Resume last session** in
**Machine at start** on the [Application page](options-application.md).

The autosave on exit goes where a quick save would: into the folder of the game that is
running, or into the machine's folder after a reset. Each folder keeps the last few
autosaves, and **Resume Last Session** loads the newest. On the
[Saves page](options-saves.md) of **Options** you can also have the machine saved every few
minutes of play, and set how many saves of each kind a game keeps.

### Save History

```{index} Save History
```

**File > Save History...** (Shift+F9) lists every game with saves: the time of its last save,
how many quick saves and autosaves it has, and their size in MB. It opens on the game in use,
with its newest save selected, so Enter loads it.

![The Save History window](images/save-history.png)

**Clear Old** deletes the saves older than the number of days next to it, in every game. The
**Old** and **Old MB** columns show what it would delete. With **Keep at least one save** on,
each game keeps its newest save however old it is.

Click a game to see its saves below, each with its type (**Quick**, **On exit** or
**Auto**), and a picture of the selected save. **Load** loads it (so does a double click),
**Delete** deletes the selected saves, and **Show in Folder** opens the game's folder.
**Delete Game** deletes every save of the selected game, and its folder. In each list the
Delete key does the same, and a right click offers it. Both ask first. When a game's last
save is deleted, the game disappears from the list.

## RZX recordings

```{index} RZX, RZX Player
```

An `.rzx` file is a recording of a whole session, played back exactly. Opening one plays
it in the **RZX Player**, on exactly the machine it was recorded on. See
[Playing an RZX](capture.md#playing-an-rzx) and
[Recording an RZX](capture.md#recording-an-rzx).

## Exit

```{index} Exit
```

**File > Exit** closes Xpeccy+ (on macOS it is **Quit** in the application menu). Before
it closes, it asks about every changed disk and tape. If you turn on **Confirm exit** on the
**Application** page of **Options**, it first asks whether to close at all. **Options...**
is in the [Tools menu](tools.md).
