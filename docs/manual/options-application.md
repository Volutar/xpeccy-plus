# Application page

```{index} Application page, Control port, DeZog port, Check for updates, Update channel, Confirm exit, Export settings, Import settings, Reset to defaults, log, log file
```

![The Application page](images/options-application.png)

- **Machine at start** - see [Machine at start](#machine-at-start).
- **Control port** - let scripts and tools control Xpeccy+ over this network port. Only
  programs on this computer can connect.
- **DeZog port** - let [DeZog](debugger-dezog.md) debug the machine from VS Code, on this
  port. Only programs on this computer can connect.
- **Check for updates**, **Update channel** - how often to look for a newer version, and
  whether development builds count; see [Updates](getting-started.md#updates).
- **Confirm exit** - ask before closing. **Pause when inactive** is on the
  [Emulation page](options-emulation.md).
- {icon}`star` **Manage favorites...** - see [Favorites menu](favorites.md).
- {icon}`save-as` **Export settings...**, {icon}`fileopen` **Import settings...** - keep all
  your settings, your own machines included, in one file, and bring them back. An import
  leaves **Control port**, **DeZog port**, the **FFmpeg** program and its options, the videos
  folder and the automatic start of a recording as they are on this computer.
- {icon}`refresh` **Reset to defaults** - puts every setting back to its default value. Your
  own machines stay.
- **Log** - a log file of what Xpeccy+ does, for reporting a problem: **Write a log
  file**, **To the console**, **Level**, **Folder**.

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
