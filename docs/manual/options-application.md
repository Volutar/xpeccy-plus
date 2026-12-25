# Application page

```{index} Application page, Control port, DeZog port, Check for updates, Update channel, Confirm exit, Single instance, Export settings, Import settings, Reset to defaults, log, log file
```

![The Application page](images/options-application.png)

- **Machine at start** - see [Machine at start](#machine-at-start).
- **Control port** - let scripts and tools control Xpeccy+ over this network port. Only
  programs on this computer can connect. It takes the
  [commands of the Console](console-commands.md), a line each.
- **DeZog port** - let [DeZog](debugger-dezog.md) debug the machine from VS Code, on this
  port. Only programs on this computer can connect.
- **Check for updates**, **Update channel** - how often to look for a newer version, and
  whether development builds count; see [Updates](getting-started.md#updates).
- **Confirm exit** - ask before closing. **Pause when inactive** is on the
  [Emulation page](options-emulation.md).
- **Single instance** - open files in the existing window instead of starting another copy; see
  [Single instance](#single-instance). On macOS the system does this itself, and there is no
  such option.
- {icon}`star` **Manage favorites...** - see [Favorites menu](favorites.md).
- {icon}`save-as` **Export settings...**, {icon}`fileopen` **Import settings...** - keep all
  your settings, your own machines included, in one file, and bring them back. An import
  leaves **Control port**, **DeZog port**, the **FFmpeg** program and its options, the videos
  folder and the automatic start of a recording as they are on this computer.
- {icon}`refresh` **Reset to defaults** - puts every setting back to its default value. Your
  own machines stay.
- **Log** - a log file of what Xpeccy+ does, for reporting a problem: **Write a log
  file**, **To the console**, **Level**, **Folder**.

## Single instance

```{index} Single instance, second copy
```

With **Single instance** on, as it is at first, only one Xpeccy+ runs. If you open a file
while Xpeccy+ is running, it opens there, as from **File > Open...**: it is run or mounted
as you chose, and if you changed the tape or disk it replaces, Xpeccy+ asks whether to save
it. The window comes to the front. If a dialog is open, the file waits until you close it.
If you start Xpeccy+ again without a file, its window only comes to the front.

A second copy still starts if:

- it has another settings folder (see
  [Where the settings are](getting-started.md#where-the-settings-are)) or is in another folder;
- it is started with `--new-instance`, or with other options that set up a copy of its own,
  such as `-m` or `--host` (see [Files](command-line.md#files)).

Files go to the copy that was started first. When it closes, they go to another one still
running.

Copies with the same settings folder write the same settings: the one you close last wins.

## Machine at start

```{index} Machine at start, Start Machine
```

With **Machine at start** on the **Application** page of **Options** you choose which
machine Xpeccy+ starts with:

- **Last machine used** - the last machine you picked yourself. If a file switched the
  machine, that machine does not count.
- **Ask** - the **Start Machine** window asks every time.
- **Resume last session** - the last machine used, and it goes on from where you left off:
  from the newest autosave, taken when Xpeccy+ closed (see
  [Autosaves](files.md#autosaves)).
- one of the machines - always that one.

On the first start Xpeccy+ asks you
(see [The first start](getting-started.md#the-first-start)). If you name a machine or a
file on the command line, the emulator does not ask (see [Command line](command-line.md)).
