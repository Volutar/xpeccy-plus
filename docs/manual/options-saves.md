# Saves page

```{index} Saves page, quick save; settings, autosave; settings
```

![The Saves page](images/options-saves.png)

On the **Saves** page of **Options** you set what a [snapshot](files.md#snapshots) carries,
where the [quick saves](files.md#quick-saves) and autosaves go, and how many of them stay.

**Snapshots**

- **Embed media** - a snapshot saved with **File > Save...** carries the tape and the disks,
  as they were. If this is off, the snapshot only links to the files. The type you pick in
  the Save dialog sets it too. Until you set it, here or in the dialog, the program asks the
  first time you save a snapshot with a tape or a disk in.
- **Load media** - when you open a snapshot, its tape and disks are put in. Anything the
  snapshot did not carry is left as it is. If this is off, the tape and the drives stay as
  they are. Quick saves and autosaves always load with their media.

**Quick saves**

- **Saves per game** - each game has a folder of its own. If this is off, all saves of a
  machine go into one folder, whatever runs on it.
- **Quick saves kept** - how many quick saves a game keeps. Past that number, a new save
  deletes the oldest. 20 by default.
- **Embed media** - a quick save or an autosave carries the tape and the disks, as they
  were, and brings them back. If this is off, a save only links to the files. It is
  smaller, but the files have to stay where they are.

**Autosaves**

- **Autosave on exit** - the machine is saved as the program closes, for
  **File > Resume Last Session**.
- **Exit autosaves kept** - how many exit autosaves a folder keeps, the game's or the
  machine's.
- **Autosave every** - saves the machine every so many minutes. Only the time the machine
  runs counts: a pause, a menu or the Debugger stops the count. **Off** by default.
- **Timed autosaves kept** - how many of those a game keeps, apart from the exit ones.

**Folder and clean-up**

- **Saves folder** - where the saves go. Pick it with the button. If the field is empty, the
  saves go to the `saves` folder in the
  [settings folder](getting-started.md#where-the-settings-are).
- **Delete saves older than** - at each start, the program deletes saves older than so many
  days, in every game. **Off** by default. **File > Save History** does the same by hand.
- **Keep at least one save** - each game keeps its newest save, however old.
