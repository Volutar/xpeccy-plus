# Floppy disks

```{index} Floppy Drives
```

The floppy drives are in the **Media** menu. **Floppy Drives** has the commands of each
drive, **Disk Manager** shows the files on the disks, and **Fast Disk Access** skips the
waits of a real drive. [Which machine has what](media.md#which-machine-has-what) lists
which machine has which drives. You set up the drives themselves in
[Machine: Floppy Disk](options-machine.md#machine-floppy-disk).

## Putting a disk in

```{index} floppy disk, Floppy Drives, Write Protect
```

```{index} see: floppy; floppy disk
```

Open a disk image with **File > Open...**, or drop it onto the window: it goes into drive A
(see [Run a program](getting-started.md#run-a-program)). To put it into another drive, use
**Open...** in that drive's submenu below.

![Media > Floppy Drives](images/menu-floppy.png)

**Media > Floppy Drives** has a submenu for each drive the machine has. The submenu is named
after the disk in the drive, or **(empty)**. The drive letter is on its icon. A star after
the name means the disk has been changed and not saved yet. Each submenu has:

- **Open...** - put a disk image into this drive. It is only mounted: nothing starts, and
  the machine stays the same.
- the other disks of the set, under **Open...** - the disks beside this drive's disk, or,
  for an empty drive, the disks beside drive A's disk. Pick one to put it in (see
  [The other sides beside an image](files.md#the-other-sides-beside-an-image)).
- **New** - put an empty disk into this drive. On a Beta Disk machine, Xpeccy+ asks
  **Format for TR-DOS?**. {icon}`ok-apply` **Yes** gives an empty TR-DOS disk ready for
  files. {icon}`cancel` **No** gives an unformatted disk, for a program that formats it
  itself.
- **Save** - write the disk back to the file it came from.
- **Save As...** - write the disk to a new file. You pick the name and the format.
- **Eject** - take the disk out.
- {icon}`fdd-door` **Door Open** - on a Beta Disk machine, open the drive's door and leave the
  disk in. The machine cannot read the disk until you pick Door Open again, which shuts it.
  Some programs ask you to open and shut the door. **Disk: Open or Shut the Door** does it
  for the drive the machine is using; it has no key until you set one on the
  [Hotkeys page](hotkeys.md).
- **Write Protect** - the machine cannot write to this disk, as with the tab on a real one.

A right-click on a drive's {icon}`diskGreen` light in the status bar opens the same menu.

## Disk formats

```{index} TRD, SCL, UDI, DSK, HFE, TD0, FDI, IMA, Hobeta, RAW file to disk
```

| Format | Opens | Saves | What it is |
|---|---|---|---|
| `.trd` | yes | yes | TR-DOS disk, sector by sector |
| `.scl` | yes | yes | TR-DOS files packed together without the empty space |
| `.udi` | yes | yes | the whole disk track by track, as the drive reads it |
| `.dsk` | yes | yes | +3 disk (extended DSK too) |
| `.hfe` | yes | yes | HxC and Gotek (FlashFloppy) image: TR-DOS or +3, every track as recorded |
| `.td0` | yes | - | Teledisk image |
| `.fdi` | yes | - | FDI image |
| `.ima`, `.img` | yes | - | 1.44 MB PC floppy |
| `.$B`, `.$C`... | yes | - | Hobeta: one TR-DOS file |

A TR-DOS disk can be up to 1 MB: 128 cylinders, the most TR-DOS can count. A real drive
stops at about 86 cylinders. With a larger image in it, the drive goes as far as the image
does. Such a disk is saved whole as `.trd`, `.scl`, `.udi` or `.hfe`. A `.dsk` holds 86
cylinders, so such a disk cannot be saved as `.dsk`.

Only a TR-DOS disk can be saved as `.scl`. If its catalog is damaged, save it as `.trd`.

An `.hfe` is saved in the version it was opened in; a disk with weak sectors is saved as
HFE v3, which can hold them. Tracks recorded in FM (single density) read as unformatted.

Xpeccy+ puts a `.trd` you open into a drive. On a ZX Evolution (TSConf), Wild Commander can also
mount a `.trd` from the SD card, and a program that works from a `.trd` in a drive may hang when
Wild Commander mounts it. To test this, copy the `.trd` to the [SD card](sd-hdd.md#sd-card) and
mount it in Wild Commander.

A **Hobeta** file is not a disk but a single TR-DOS file. Opening it into a drive adds the
file to the disk that is there. If the drive is empty, it gets a new TR-DOS disk with the
file on it.

You can open any other file as **RAW file to disk**. It is copied onto the TR-DOS disk in
the drive as one file, named after the host file. A file longer than 65280 bytes is split
into several parts.

## The boot file

```{index} boot file, file menu, Disk with no boot file
```

Most TR-DOS disks start with a file named `boot`, which the machine runs when it boots from the
disk. If a TR-DOS disk has no `boot` of its own, Xpeccy+ starts the disk anyway when TR-DOS looks
for that file, that is when the machine boots from the disk or you enter `RUN` with no name:

- a disk with a single BASIC program, and nothing saved with the Magic button, starts that program;
- any other disk with something to start shows a menu of its programs.

![The menu of a TR-DOS disk's programs](images/disk-file-menu.png)

Move with the cursor keys or `Q`, `A`, `O` and `P`, and start a program with `Enter`, `Space` or
`M`. With the mouse, point at a program and click it. The wheel moves the cursor, and `<` and `>`
at the top show more columns. A joystick and the grabbed mouse work too. `C` adds the disk's code
files to the list; press it again to take them off. `Caps Shift`+`Space` closes the menu and
leaves you in TR-DOS. Programs saved with the Magic button are in the menu too, and go on from
where they were saved.

Nothing is written to the disk, so saving it changes nothing in it. Any other command works as on a
real machine, so `RUN "name"` with a wrong name still says `No File(s)`.

To change this, open the **Machine** page of **Options** and click the {icon}`settings` gear in
the **Floppy disk** row. **Disk with no boot file** has:

- **Show a file menu** - the menu above. The button next to the list sets the color of its
  cursor, and the panel is a darker shade of it.
- **Start boot.$B** - a boot file starts instead of the menu, as if the disk had it. The button
  next to the list picks another file, and the list then shows its name.
- **Off** - TR-DOS finds no file to run.

A boot file is a BASIC program in a Hobeta file (`.$B`) of up to 32 sectors. `boot.$B` is in the
[settings folder](getting-started.md#where-the-settings-are). A boot file longer than 7 sectors
needs a double-sided disk of 80 cylinders.

This works with the TR-DOS ROMs that come with Xpeccy+. With another version of TR-DOS, a disk
with no `boot` may not start.

In [netplay](netplay.md) the host's choice and boot file apply to everyone. The menu is not shown
in netplay: if the host has picked it, the host's boot file starts instead.

## Fast Disk Access

```{index} Fast Disk Access
```

Real drives spend time moving the head and waiting for the sector to come around, and the
disk system waits too - for the motor to spin up and the head to settle. **Media > Fast
Disk Access** skips all those waits, and TR-DOS and +3DOS take in a sector at once, so
disks load several times faster. The same switch is in the **Disk Manager** and in
**Machine: Floppy Disk**.

A game that loads through TR-DOS's routines loads fast too. A +3 program that drives the
disk with a loader of its own - most copy-protected games do - gets the drive's real timing
even with the switch on, because such loaders count on it.

## Changed disks

```{index} disk; saving, Save Changed Disks, Remember mounted media, Save changes automatically
```

What the machine writes to a disk stays in memory: the image file changes only when you
save the disk.

**File > Save Changed Disks** asks about each drive whose disk was changed:
**Disk A: game.trd has been changed. Do you want to save it?** **Yes** writes the disk to its
file, **No** goes on without saving it, **Cancel** stops asking. For a new disk that has no
file yet, it asks for a file name. It does the same for a disk opened from a format Xpeccy+
reads but does not write, such as `.td0`, `.fdi` or `.ima`. If a save fails, a message says
why, and the disk stays changed.

The emulator asks the same question before you eject or replace a changed disk, and when you
close Xpeccy+. **Cancel** keeps the disk in the drive, or keeps Xpeccy+ open.

With **Remember mounted media** on the **File types** page of **Options**, the disks in the
drives are opened again at the next start.

### Saving by itself

With **Save changes automatically** on the same page, a changed disk is written
to its file about a second after the machine stops writing, and every five seconds while it goes
on writing. You are not asked about such a disk when you eject it or close Xpeccy+. The setting is
off at first. No copy of the old file is kept, so leave it off if you want to be able to throw the
changes away.

The new file is written beside the old one, checked, and only then takes its place: if your
computer loses power, you have the old file or the new one. A file with `.part` in its name may then
stay beside the disk's file. Once you see that the disk opens, you can delete it.

Some disks are not saved this way. A message says why once, and Xpeccy+ asks about the disk as
usual:

- a disk from an archive, a new disk with no file yet, a read-only file;
- a format Xpeccy+ does not write, and `.scl`, which holds files only and drops the rest of the disk;
- a disk with something its format cannot hold, such as an unusual track in a `.trd`;
- a disk that a quick save or a snapshot put in the drive;
- a file that another program changed after you opened it, or that Xpeccy+ could not read whole;
- a file that cannot be replaced safely: it has a second name (a hard link), another program keeps it
  open, or Xpeccy+ cannot make new files in its folder.

In Netplay, the disks that came from the host are not saved on your computer, and no message is shown.

Save the disk yourself with **Save** or **Save As...**, and it is saved by itself from then on, if
its format allows that. If a write fails, for example because the disk of your computer is full, a
message says so, and Xpeccy+ tries again every 30 seconds.

## Disk Manager

```{index} Disk Manager, Copy to tape, Save as Hobeta, Save as RAW
```

![The Disk Manager](images/disk-manager.png)

**Media > Disk Manager** shows what is in the drives and on the disks. The {icon}`fdd_disk`
toolbar button opens it too, and so does a click on a drive's {icon}`diskGreen` light in the
status bar, which opens that drive's tab. In the picture, drive A holds Fire 'n Ice
(n-Discovery, 2003).

- **Tabs** - one for each drive, named after the disk's own TR-DOS label or the file name.
  **Fast disk access** beside them is the same switch as in the **Media** menu.
- **The line under the tabs** - the file in the drive (its arrow lists the other disks of
  its set), then buttons to {icon}`fileopen` open a disk image, {icon}`doc-new` insert a
  new disk, {icon}`floppy` save changes to the disk image, {icon}`save-as` save the
  disk to a new file, {icon}`tape-eject` eject it, and on a Beta Disk machine
  {icon}`fdd-door` open or shut its door, then {icon}`tape-prev` the previous
  and {icon}`tape-next` the next disk of the set (gray if the disk has none), and the
  **Write protect** box. They do what the **Floppy Drives** menu does.
- **The catalog** - the files on a TR-DOS disk: **Name**, **Ext**, **Start**, **Length**,
  **SecLen** (length in sectors), **Trk** and **Sec** (where the file begins). A +3DOS disk
  has columns of its own (see below). Any other disk shows no catalog. If a +3 disk starts
  its own loader and has no +3DOS directory, as copy-protected games are made, the line at
  the bottom says so: **+3 boot disk, no +3DOS catalog. Start it from the Loader**.
- **The line at the bottom** - the disk's label, how many files and deleted files it has,
  free sectors, and **modified** if it has unsaved changes. While the drive's motor runs,
  **Head on track** shows where the head is, and the file under it is shown in bold.

Select one or more files in the catalog (Ctrl or Shift for several) and use the buttons on
the right:

- {icon}`tape` **Copy to tape** - add the files to the tape in the [Tape Player](tapes.md),
  as BASIC programs or code blocks. A file whose length does not match the number of sectors
  it occupies (several files joined into one) is skipped.
- {icon}`dollar` **Save as Hobeta** - write each file to a folder you pick as a Hobeta file
  (`name.$C`).
- {icon}`filebin` **Save as RAW** - write each file's bare data, with no header (`name.C`).

The window is kept up to date as the machine runs: a file the program writes shows up in
the catalog straight away.

### +3DOS disks

```{index} +3DOS; Disk Manager, CPC disk
```

A +3 disk shows its files too, and so do the CPC system and data disks, which the +3 also
reads. The columns are **Name**, **Ext**, **Type** (**Program**, **Numbers**, **Chars** or
**Bytes**), **Start** (a program's autostart line, or the address of code), **Length**,
**Size** (the space the file takes on the disk), **Trk** and **Sec**. A file in a user area
other than 0 has its number before the name, as `3:GAME`. The line at the bottom says which
kind of disk it is, how many files it has and how much space is free.

The buttons work as on TR-DOS. {icon}`tape` **Copy to tape** and {icon}`dollar`
**Save as Hobeta** need the file's +3DOS header, which gives its type, address and length. A
file without a header is skipped. {icon}`filebin` **Save as RAW** writes the data without
the header, or the whole file if it has none.
