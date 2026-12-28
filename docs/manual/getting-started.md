# Getting started

## Download

```{index} download, installation, AppImage
```

Every release is on the [releases page](https://github.com/dotkoval/xpeccy-plus/releases).
Pick the file for your system:

| System | File | |
|---|---|---|
| Windows 10 or 11 | `xpeccy-plus-<version>-win-x64.zip` | |
| Windows 11 on ARM | `xpeccy-plus-<version>-win-arm64.zip` | Snapdragon and other ARM64 chips |
| Windows 7 or 8.1 | `xpeccy-plus-<version>-win-x64-legacy.zip` | 64-bit |
| | `xpeccy-plus-<version>-win-x86-legacy.zip` | 32-bit, Pentium 4 or later |
| Linux | `xpeccy-plus-<version>-linux-x86_64.AppImage` | |
| macOS | `xpeccy-plus-<version>-macos-arm64.dmg` | Apple silicon |

You do not need to install anything else. Machines, ROM images and settings come with
Xpeccy+, so it runs right away.

**Windows.** Unpack the archive to any folder you can write to, and run `xpeccy-plus.exe`.
On Windows 10 (version 1903 or later) and 11, folder and file names may use any letters
(Cyrillic, Greek, Chinese...). On older Windows, use only the letters of the system's language.

**Linux.** Allow the file to run (`chmod +x`, or the file's properties), then run it. You
need a distribution no older than Ubuntu 22.04 (glibc 2.35).

**macOS.** You need macOS 13 or later on a Mac with Apple silicon. Open the disk image and
drag **xpeccy-plus** into Applications. Xpeccy+ is not signed by a registered
developer, so macOS refuses to start it the first time. Open
**System Settings > Privacy & Security**, find the message about Xpeccy+ and click
**Open Anyway**.

## The first start

```{index} first start, Which machine to start?
```

On the first start, Xpeccy+ asks which machine to run:

- **Which machine to start?** - pick any of the built-in machines.
- **Next time** - **Start last machine used**, **Ask again**, or **Start this one**.

You can change this later on the **Application** page of **Options**.

## Run a program

```{index} Open, Run, Mount, Remember my choice, drag and drop, media; run or mount
```

To open a file, do one of these:

- choose **File > Open...**;
- drop the file onto the window;
- give its name on the command line: `xpeccy-plus game.tzx`.

A snapshot (`.szx`, `.z80`, `.sna`) continues right away from where it was saved.

You can **run** a tape or a disk, or just **mount** it. Run resets the machine and starts
the program. Mount only puts the tape or disk in, as you would put it into a real recorder
or drive. The first time, Xpeccy+ asks which one you want. Tick **Remember my choice**, and
the question does not come again; you can change the choice later on the **File types**
page of **Options**. To get the question for one file, hold Shift while you open or drop it.
When a [divMMC](divmmc.md) is on, Run starts a tape after a Hard Reset, and it cannot start
a disk in a drive.

```{index} machine; switched by a file
```

If the current machine cannot run the file (a +3 disk on a Pentagon, for example), Xpeccy+
switches to a machine that can. If the file names a machine, Xpeccy+ switches to that one.
A `.z80` or `.szx` snapshot always opens on the model it names, even when the current
machine could run it. The next time you open a file that your own machine can run, Xpeccy+
switches back to your machine.

```{index} Choose a Machine
```

On the **File types** page of **Options** you set this for each kind of file:

- **Auto** - switch only when needed, then back to your machine. A `.z80` or `.szx`
  snapshot opens on the model it names. If a snapshot needs the ROM of its own model but
  does not say which model, you are asked, as with **Ask**;
- **Ask** - whenever there is a choice, the **Choose a Machine** window lists the other
  machines that can run the file, with the one named in the file first. **Switch** goes to
  the machine you pick, **Keep** stays on the current one, and **Cancel** does not open the
  file. The window does not appear when the current machine is the one named in the file,
  or when only one machine can run the file;
- **Keep current** - never switch the machine;
- or one machine that always opens this kind of file.

## Where the settings are

```{index} settings folder, config.conf, roms folder, --confdir
```

```{index} see: configuration folder; settings folder
```

| System | Folder |
|---|---|
| Windows | `config` beside `xpeccy-plus.exe` |
| Linux, macOS | `~/.config/xpeccy-plus` (or `$XDG_CONFIG_HOME/xpeccy-plus`) |

Everything you change is kept in this folder: the settings in `config.conf`, the ROM images
in `roms`. To replace a built-in ROM image, put a file with the same name into `roms`.

On Windows the settings are in Xpeccy+'s folder, so you can move or copy the emulator
together with its settings. To use a different settings folder, start the emulator with
`--confdir <folder>`.

## Updates

```{index} updates, Check for Updates, Update channel, development build, nightly build, What's New, Restart Now
```

Once a day, Xpeccy+ asks GitHub whether a newer version is out. If there is one, a window
shows what is new since your version. **Download** gets the new version (on some systems
the button is **Update**, see below), and **Later** closes the window until the next check.
The window also has two settings, which are saved as soon as you change them:

- **Check for updates** - **Every day**, **Every week** or **Never**.
- **Update channel** - **Releases**: only new releases. **Development**: also the
  development build, which is made each night from the newest code; a release newer than
  the last development build is offered too. A release is set to **Releases** at first, a
  development build to **Development**. After a development build updates to a release,
  the channel stays **Development**.

Both settings are also on the [Application page](options-application.md).
**Help > Check for Updates...** checks right now.

On Windows, and with the Linux AppImage, the window has **Update** instead of **Download**.
Xpeccy+ downloads the new version, checks it and gets it ready. **Restart Now** closes
the emulator the usual way (it saves the machine and asks about a disk with unsaved changes)
and starts the new version. With **Later**, the new version replaces the old one when you
quit.

- On Windows only Xpeccy+'s own files change: the folder keeps its name and place.
  In `config`, your settings, machines, NVRAM, cards and the files you added are never
  touched. If you changed a file that came with Xpeccy+, such as a ROM image you
  replaced, your file is kept. If the new version has a new copy of that file, the copy
  goes to `config\update-<version>`, and the emulator tells you so.
- If an update is cut short, for example by a power cut, it is undone at the next start.
- A build is updated only to the same kind: x64 to x64, `arm64` to `arm64`, and each
  `legacy` file to itself. To change the kind, download the other file yourself. If a new
  version has no file like yours, the window says so and offers the release page.
- On Windows 11 on ARM, an x64 or `legacy` build runs under emulation, so it updates to the
  native `arm64` build instead, which runs 1.5 to 2 times as fast there. When there is no
  new version, the check offers the `arm64` build of the version you have, once;
  **Help > Check for Updates...** offers it every time. **Switch** puts it in place, as an
  update does. **Don't Ask Again**, in the switch window or the update window, keeps your
  build: it is updated to its own kind, and only **Help > Check for Updates...** offers the
  switch.
- If you cannot write to Xpeccy+'s folder (for example, in `Program Files`), the window
  offers **Download** instead.
- The AppImage file is replaced with the new one.

On the very first start Xpeccy+ does not check for updates, and `--no-update-check`
skips the check for one run. The check sends a request to `api.github.com`, and for the
list of changes one more to `raw.githubusercontent.com`. The requests carry only the
emulator's version. With **Never** or `--no-update-check`, the weekly check for a newer list of
the [Online Library](files.md#online-library) is off too.

A build you made yourself, or one from a Linux distribution's package, checks for updates
only if you turn the check on. It then offers the release page, not a file.

## This manual

```{index} Manual
```

**Help > Manual** opens this manual from Xpeccy+'s own files, so it needs no network. In a
development build it opens the manual on the web, which is kept up to date with these builds.
It opens in the language of your system if the manual has that language, and in English if
it does not. You can switch the language at the top of the left column.
