# Changelog

Notable changes in Xpeccy+, newest first. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), versions use CalVer
(`YEAR.NUMBER[.PATCH]`).

Xpeccy+ starts from [Xpeccy](https://github.com/samstyle/Xpeccy) build `20260807`. Anything
before that point is upstream's history and is not repeated here.

## Unreleased

### Added

- **Open with Xpeccy+**: choose which files open in Xpeccy+ when you double-click them, in
  Options > File types (Windows and Linux).
- **macOS**: Finder offers Xpeccy+ for `.szx`, `.nex`, `.snx` and `.pok` files too.
- **Keys and joysticks by command**: `press p 5` holds P for 5 frames, `press p` until
  `release p`, and `joy up+fire` holds the joystick until the next `joy`. They work in the
  Console, in scripts and through the control port. These and the memory commands also take
  commas, as BASIC does: `poke 32768,5`.
- **`run N`** runs N frames and pauses, so a script on the control port can play step by step, the
  same every time.
- **Breakpoint marks in the Debugger**: a line with a breakpoint has a mark before its address.
  Its shape says what the breakpoint is, and whether it is on and has a condition; the tip tells
  the rest. Click there to set or clear a breakpoint.

### Changed

- **Netplay on the ZX Spectrum Next**: joining a program, or the host opening one during a session,
  is faster when both sides have the same System/Next release. Only the program's files and a few
  MB more are sent. Both sides need this version.
- **Control port**: `open` with a `.nex` or `.snx` file switches to the ZX Spectrum Next, as
  File > Open does.
- **`--bench`**: if a file does not open, nothing is run and the exit code is 3.
- **Drive sound**: when a 3.5" drive's head crosses several tracks at 12 ms a track, as on the
  +3, you now hear a recording made at that speed. *(recorded and cleaned up by Volutar)*
- **Debugger**: in the code and tables of a known ROM, a number no longer shows as a label, and an
  address below 0100 shows its name.

### Fixed

- **Integer Scale with a bezel**: the picture no longer gets smaller when you make the window bigger.
- **Bezel**: the light running along the hexagons stays smooth in slow motion.
- **Gamepads**: a button held while you pause and resume no longer leaves its key pressed.
- **Netplay**: a joystick direction the host holds over a pause or Fast Mode stays held, and a key
  pressed then no longer sticks when the Console opens.
- **Quick saves**: loading an older save of a two-sided game names the right side in the title.
- **WAV**: a tape too long for a WAV file is refused at once, not after filling the disk. A very big
  WAV no longer crashes the program: it is read in part.

## 2027.1 - 2027-01-01

### Added

- **Online Library** in the File menu: find a game, a demo or a program by its title, author,
  publisher or year, and open it. The window shows the program's screens and has a link to its web
  page. Downloaded files are kept for the next time.
  - **ZXDB**: 26,500 programs, downloaded from Spectrum Computing, with links to games' maps.
    Programs whose owners do not allow downloads are not in the list. Once a week the window checks
    for a newer list, and **Update** checks at once.
  - **ZXArt**: 58,000 demos, games and other programs of zxart.ee, with what the site says about
    them. Pick it in the first box. Once a day the window checks for new programs. A few programs,
    such as those still on sale, are listed but cannot be opened.
- **Slide show**: File > Slide Show shows the pictures of zxart.ee over the machine, one after
  another, with music from the site if you like. Pick them by rating, years and author. The machine
  goes on when you end the show.
- **More picture formats** in File > Open: attributes alone, gigascreen, chr$, 8x1 multicolor
  (`.mlt`, `.mc`, Timex).
- **Cheats for known games**: when you open one of about 2,800 games, a message says that there are
  cheats for it. Open **Tools > Cheats**, and Xpeccy+ downloads them from Spectrum Computing. None is
  on until you tick it. Turn the offer off in Options > File types.
- **ZX Spectrum Next KS3**: a new machine, the third Kickstarter's Next with core 3.03 and 4 MB.
  It runs faster at 28 MHz, and its DMA can copy a rectangle, skip a transparent color or fill an
  area. The ZX Spectrum Next SD Card window can make a card with **System/Next 26.11a** for it; you
  can pick 26.11a or 24.11 on both Next machines.
- **Joysticks and gamepads**:
  - **A second Kempston joystick**, on port 55, for two-player programs that read it: **Joystick 2**
    in Options > Machine, shown while the first is a Kempston, 5-bit or 8-bit with Fire 2 to Fire 4.
    While it is on, you can pick **Port 55** for a player in the Gamepads window. The Profi and
    ZXM-Phoenix cannot have it, as their boards use this port.
  - **Fuller joystick**, on port 127, for games that list it among their controls: pick it for
    **Joystick** or, beside a Kempston, for **Joystick 2**, on the 48K, 128K, +2, +2A and +3.
  - **Fuller Box** for the 48K: its sound chip, on ports 63 and 95, is a new choice for **PSG** in
    Options > Machine, and picking it switches the Fuller joystick on too. Crazy Cars 2+ plays
    through it.
  - **ZX Spectrum Next**: every button of the Next's joysticks can be set in the Gamepads window, X,
    Y, Z and MODE too, and the input overlay shows them. Player 2's Kempston is now the right
    joystick.
  - **Six-button gamepads**, such as the 8BitDo M30: the Gamepads window names their buttons as on
    the gamepad, and on the ZX Spectrum Next each presses its own letter. If Xpeccy+ does not know
    yours, type `input.gamepad.layout six` in the Console.
- **Console**: Shift+\` or Tools > Console opens a list of the messages from Xpeccy+, with warnings
  and errors from the event log. Type `video.border full` or `sound.volume 80` to change a setting,
  `quick.save` to do what a hotkey does, `dump` or `poke` to work with the machine. Tab completes
  names, `help` lists them, and `info` shows what to add to a bug report. `exec FILE` runs a file
  with commands, and `--exec` on the command line runs a command at start. The control port takes
  the same commands.
- **Watches over the picture**: the Watcher can show values from memory, such as lives, ammo or a
  timer, over the running game. Turn on **Show over the picture** for a watch and drag the block
  where you want it. Screenshots and videos have it if their source is **Screen**. The Watcher now
  keeps its watches for each game between runs, and Debugger sessions (`.xdbg`) save them.
- **Save changes automatically** in Options > File types: what a program writes to a disk or tape
  reaches its file about a second later, with no question. Off by default.
- **48 BASIC by letters**: type PRINT as P, R, I, N, T, as in 128 BASIC, on the 48K, in the 48 BASIC
  of the other machines and at the TR-DOS prompt. Turn it on in Input > Keymap > Type BASIC by
  Letters. The ROM is not changed.
- **Hexagons behind the bezel** can have a light of any color, not only red: use the button beside
  **Backdrop** in the Bezel settings. A new backdrop, **Hexagons with rainbow lights**, gives each
  light its own color.
- **Streaming with OBS** on Windows: a Game Capture source now shows only the picture and what is
  drawn over it, such as messages, with no menu bar, toolbar or status bar. Borderless Window is no
  longer needed for that.
- **Single instance**: a file you open while Xpeccy+ is running now opens in the same window
  instead of starting another copy. On Windows and Linux you can turn it off in Options >
  Application, or start one more copy with `--new-instance`.
- **Indicators and OSD** in the View menu hides the indicators, messages, watches and the input
  overlay at once. You can give it a hotkey.
- **Snapshot format** in File > Save: pick SZX, SNA or Z80 in the list of file types instead of
  typing the extension.
- **NeoGS ZX-DMA**: games and demos that read or write the card's memory directly now work.

### Changed

- **TR-DOS disks with no boot file** still start, but Xpeccy+ no longer writes a boot file into them,
  so a disk you save has only its own files. If the disk has a single BASIC program and nothing saved
  with the Magic button, that program starts at once. Any other disk shows a menu of its programs,
  which you can use with the keyboard, a joystick or the mouse. This works for `.hfe` disks and full
  disks too. In Options > Machine > Floppy disk you can set the menu's color, choose a boot file to
  start instead, or turn this off.
- **Crisp Text** now has three modes in View > Crisp Text: Off, Auto and Always. Auto redraws text
  only on screens that have it and leaves most games and pictures alone, so you can keep it on.
  Always works as before; use it for a screen with little text. Alt+C switches the modes. If you had
  Crisp Text on, it is now in Auto. Its **Aa** sign in the status bar is gray while no text is
  redrawn, and no longer moves the lights beside it.
- **Even frames**: with **Low latency** on, frames now come at even intervals, so motion is smoother
  and the refresh rate of a G-Sync or FreeSync monitor is steadier.
- **Bezel**: the picture's reflection in the bezel's inner edge is now sharp by the glass and blurs
  more and more away from it, as on a real monitor. A new **Blur** slider sets how fast it blurs;
  each bezel keeps its own value. **Frame** and **Themed Frame** now reflect less by default.
- **Messages and signs over the picture**:
  - Messages have a new font with Cyrillic, Ukrainian and accented letters, sharp at any screen
    scale. Options > Appearance can set another one. Up to five messages are shown at once, and they
    slide up and down when others come and go.
  - Signs are redrawn in one style. They are smaller in a 1x window, and you can choose their size in
    Options > Appearance > Configure indicators. The SD card has a sign too.
- **Status bar** has two rows in a small window, so the machine's name, the lights and the speed are
  no longer cut off. Its tape, SD card and joystick lights are redrawn to match the signs.
- **Netplay**:
  - This version and older ones cannot play together. If one tries to join the other, both players
    see why it cannot.
  - On a TR-DOS disk with no boot file, netplay shows no file menu. The host's boot file starts for
    everyone, or nothing if the host has this turned off.
  - If you have not set your name, you now get one such as `Player-7K3F` instead of Player. You can
    change it.
  - A guest can no longer use DeZog, import settings or reset them to defaults during a session.
- **Tape Player**: the list now shows where each block starts, and the bar shows the time played and
  the length of the whole tape.
- **Gamepads**: **Custom** now shows the Spectrum keys it presses, such as `Custom (OKZX + Space)`.
  The message about a connected gamepad names its joystick, and picking a device, a joystick or
  bindings in the Gamepads window shows a message too.
- **Screen files**: a click or a key pressed by accident no longer closes a screen shown over the
  machine. Press Esc, or pick **Close Picture** in the right-click menu.
- **Virtual Keyboard**: its own right-click menu now has **Show**, so you can hide a docked keyboard
  from there.
- **Text fields in tool windows**, such as the Watcher's: Ctrl+C, Ctrl+Left and the other editing
  keys now work on the text, even if they are also hotkeys.
- **Smaller downloads**: the Windows packages are about 6 MB smaller, because the manual's pictures
  are stored once, not once per language. Development builds no longer include the manual: their
  Help > Manual opens the latest one on the web.
- **Debugger**: a small number, as in `LD HL,#0000`, is no longer shown as the name of a ROM routine.

### Fixed

- **Rare crashes on Windows**: at start, when a file dialog opens for the first time, or when VSync
  is turned on again on some computers. A drive could also be missing from the dialog's list.
- **Saving files**:
  - Saving to a full or missing disk now shows an error and leaves the old file whole. Before,
    Xpeccy+ could say the file was saved, close, and leave it cut short.
  - Saving a disk no longer loses part of it. With a drive set to one side or 40 tracks in Options, a
    larger disk was cut when saved as DSK, UDI or HFE. TRD, UDI and DSK also lost tracks past 80 or
    84.
  - Saving as SCL a disk that is not TR-DOS, or one with a damaged catalog, now shows an error.
    Before, Xpeccy+ could crash.
  - A TAP saved from the Tape Player after a recording now has the bytes the program wrote. Before,
    every byte of #80 and more could lose its top bit.
  - Saving under a name with no extension now asks before it replaces a file. Before, `Elite`
    replaced `Elite.szx` without a question. A name such as `Elite 1.2` also stays whole when you
    pick another type.
  - Hard disk and SD card images are safer if the power fails.
- **Rewind** no longer empties a drive whose disk was put in after the moment you go back to. An unsaved
  disk could be lost this way with no question. A disk you took out since stays out.
- **Folder as a disk or card**: if a file in the folder cannot be read, the machine gets a read
  error. Before, it got zeros and could write them back over the file. The folder also keeps its
  **Write Protect** at a Hard Reset and when you switch machines; before, it was turned off.
- **Files on other computers** on Windows: Xpeccy+ now also asks before an SZX snapshot, an RZX
  recording or a Debugger session opens a file there through a link in a folder. Links that lead to
  a shared folder you have not opened anything from are not shown in file dialogs, and not used for
  what Xpeccy+ finds by itself: other sides, labels, gamepad bindings, cheats and files of a folder
  used as a disk or card.
- **Keys and hotkeys**:
  - Fast forward, slow motion, rewind and Fast mode no longer stay on after you release the key if
    you pressed or released Shift, Ctrl or Alt meanwhile, or switched to another window.
  - A Spectrum key no longer gets stuck when you press Shift, Ctrl or Alt before letting it go.
  - On Windows, Shift, Ctrl and Alt reach the machine at once. Before, they came up to 20 ms late,
    and a quick press could be missed.
- **Gamepads**:
  - Picking another connected gamepad for a player now switches to it. Before, the window showed the
    new one while the old one went on playing.
  - A fire button you hold no longer lets go when you release another button, or a Turbo one, set to
    the same fire. The same goes for two buttons on one action, such as Fast mode, even if one is set
    to the action's PC key.
- **Netplay**:
  - A tape the host records on or edits now changes for the guests too. Before, they were
    disconnected. So does a disk or tape the host changes from the Debugger, the Tape Player or the
    Disk Manager.
  - Guests now play the tape at the host's tape speed. Before, a speed other than 100% could
    disconnect them.
  - A player whose computer is busy for a few seconds, for example reading a big file, is no longer
    taken for disconnected.
  - Endless resyncs are gone when a guest's floppy drives or SD card protection are set differently
    from the host's, and on TSConf when a program writes to the SD card.
  - On the ZX Spectrum Next, guests no longer need a resync right after joining, or now and then in
    the middle of a game.
  - Your own SD card with **Write Protect** on is no longer written to when the host's card is not
    protected. This happened on TSConf.
  - A TR-DOS program that uses a disk past its 80th cylinder now runs the same for the guests.
  - A guest that joins while the host pauses now sees **Held by the host** at once, and if your own
    machine was paused when you joined, the game no longer stands still.
  - Breakpoints no longer spoil a session. A guest's are counted and logged, but do not stop its
    machine.
  - If a session ends while a guest has Options open, **OK** no longer saves the host's tape and
    disk settings as the guest's.
  - Started with `--confdir` and a relative path, Xpeccy+ could not join a host whose machine differs
    from its own. Now it can.
- **Tapes**:
  - Auto play no longer starts the tape in the player while High Steel waits for a key.
    *(reported by Sergej Wally)*
  - When a program has loaded and only silence is left on the tape, the tape now goes to its end.
    Before, the Tape Player could stay at 99%.
  - Tape images that are cut short or damaged no longer hang Xpeccy+ or use up its memory.
  - WAV tapes with more than 10 minutes of silence in the middle no longer lose what comes after it.
  - SZX snapshots with a TZX or PZX tape now open in other emulators at the tape block they were
    saved at, and theirs open here at the right block, also on a TZX tape with jumps, calls or loops.
    Snapshots saved before still open where they were.
- **Quick saves**: each program of an archive now has its own saves, and so does a Hobeta file
  picked from a drive's list. Saves made before still load.
- **NeoGS on a Pentagon 1024**: a program that sends data to the card no longer switches the machine's
  memory by accident and hangs.
- **ZX Evolution (TSConf)**:
  - A screen line now shows only the tiles and sprites the real machine has time for; the rest
    are cut off. How many fit depends on the video mode and on how much the CPU uses the memory.
  - DMA now takes as long as on the real machine while the picture is drawn. Compared to 2026.12.1,
    it is a little slower with the graphics on and faster with them turned off.
  - At 14 MHz the CPU now slows down as on the real machine when it writes to memory while a
    256-color picture is drawn, and short DMA transfers take as long as on the real one.
    *(reported by Alfest)*
  - Opening an SPG file whose resident address is below `#4000` now shows a warning, because Wild
    Commander cannot start it. *(reported by Alfest)*
- **ZX Spectrum Next**:
  - Switching the CPU speed now takes as long as on the real machine.
  - With a 3-frame Anti-flicker mode on, a still picture no longer keeps traces of what was there
    before.
  - Programs can now see when the NMI and DRIVE buttons are held (F9 and F10 with Grab Keyboard on).
  - Opening a `.nex` with no System/Next downloaded yet now asks one question instead of two, and
    Cancel leaves you on the machine you were on.
  - A `.nex` that needs a core newer than 3.02.03 now opens on the ZX Spectrum Next KS3.
  - `--bench-shot` pictures no longer have lines of an old frame at the bottom after a switch from
    50 to 60 Hz. *(reported by Alfest)*
- **Window**:
  - On Windows, the window no longer jumps around when you enter or leave fullscreen.
  - Started in fullscreen, the Windows 7 and 8.1 builds now cover the screen instead of standing to
    one side, and Borderless Window no longer gets a title bar when you leave fullscreen.
    *(reported by Volutar)*
  - After you turn Borderless Window off, the next start opens the window exactly where it was.
    Before, it could be a little to one side.
- **Crisp Text**:
  - With Anti-flicker on, moving logos and scrollers no longer get solid bars and odd marks.
    *(reported by Volutar)*
  - The first letter of a line that starts at the screen's left edge is now redrawn too, and text in
    4 dot fonts starts where the machine draws it, not half a dot to the left.
  - The Independent Faraon Text Editor's text is now redrawn in full, and letters that came out wrong
    in some e-zines and intros are right: T, 1, s, N, W and others.

## 2026.12.1 - 2026-12-22

### Changed

- **Control port**: the network port for scripts that control Xpeccy+ is now off unless you turn
  it on: Options > Application > Control port, or `--control` and `--control-port N` on the
  command line.
- **Import settings**: Control port, DeZog port, the FFmpeg program and its options, the videos
  folder and the automatic start of a recording stay as they are on this computer.

### Fixed

- **Netplay**:
  - Turn Off for Now in the ULA snow message no longer disconnects a guest; it clears the snow
    from your own picture only.
  - A host on a 48K that opens a 128K `.z80` snapshot no longer loses its guests.
  - A guest's computer no longer looks for files or servers under the names of the host's tapes
    and disks, and the host no longer sends the folders they are in. Update if you join sessions
    of people you do not know.
  - A message or question shown on the host's side while a file opens, such as the one about
    hardware a snapshot needs, no longer disconnects the guests.
  - A new disk the host makes, and a tape or disk the host ejects, now change for the guests too.
    Before, a guest on a Beta Disk machine was disconnected, and one on a +3 did not get the disk.
- **Bezel**: a window whose bezel does not fit the screen keeps its size and zoom after a
  restart, and None gives the usual size back. If 2026.12 already left your window cut, pick
  its size in View > Size once.
- **File names** are shown as they are in messages and tooltips, also with `<` in them.
- **Control port**: a connection that starts a command and does not finish it within 10 seconds
  is closed.
- **SZX snapshots, RZX recordings and Debugger sessions**: Xpeccy+ asks before it opens a file
  on another computer that a snapshot, recording or session from someone else uses, or a save of
  yours made while you were a guest in a netplay session. It no longer opens Windows shortcuts
  (`.lnk`) named in a snapshot or session.
- **Folder as a disk**: a file that could not be saved, for example because another program had it
  open, is tried again until it is saved, also when you eject the folder or close Xpeccy+. A
  **(recovered)** copy is kept meanwhile, and each new failure is reported. Paths longer than 260
  characters work on Windows.
- **SZX snapshots**: a tape or disk that a snapshot carries without a file name gets the
  snapshot's name, and Save asks where to put it. Changes saved to it before could be lost when
  the snapshot was opened again.
- **TAP files**: a tape with a block too long for a `.tap` is no longer saved as a broken file, and
  no longer crashes Xpeccy+; a message offers WAV instead.
- **Video recording**: changing the sound rate while recording no longer puts the sound out of step,
  recordings longer than 6 hours keep all of their sound, and if FFmpeg fails, what was recorded
  is kept.
- **Settings**: a very long line in the settings file no longer stops Xpeccy+ from starting.

## 2026.12 - 2026-12-20

### Added

- **Netplay**: Tools > Netplay lets players on different computers play one machine together
  over the internet. One player hosts, the others join from a list on the netplay server; no
  ports need to be opened.
  - Up to four players; more can join as navigators, who point and draw over the picture, or as
    observers. A session can have a password.
  - Builds of different versions can play together, with a warning if they emulate the machine
    differently; each player's version is shown. A guest gets the host's machine as is, with
    ROMs matched by content, and stays in sync, also on a ZX Evolution or another machine with
    an IDE drive and when a Next changes its CPU speed.
  - A lost connection pauses the game and shows the reason, with Rejoin. The host can wait for
    players to rejoin, from 30 seconds to no limit (Options > Network > On disconnect), and can
    kick a guest from Players. A player can switch to drawing for a while and keep their place
    (Tools > Netplay > Draw). The status bar shows packet loss next to the ping.
  - On joining, a guest's tapes and disks that the host does not have are ejected; changed ones
    are offered for saving first. The host's Next SD card is sent to the guests, up to 256 MB of
    files, at the connection's speed, with progress shown on both sides and without slowing the
    host's game. A folder card is sent too once the host agrees, and the folder is read-only for
    the session. A Next program opened from a folder over 128 MB, such as a busy Downloads, is
    put on the card without the folder, so guests can join. Guests keep the card, so rejoining
    with the same card is quick.
- **Drive sound**: emulated floppy drive sounds - head steps and seeks (all 128 cylinders of a
  1 MB disk too), motor, disk insert and eject, door - recorded from real 5.25" and 3.5" drives,
  bare or in a case, chosen per drive on Machine: Floppy Disk. Media > Drive Sound turns it on
  and offers to turn Fast Disk Access off; a custom pack sets its own levels. Off by default.
  *(recordings, and how they are joined, by Volutar)*
- **Volumes as a mixer**: Options > Sound > Volumes has a checkbox for each device that removes
  it from the sound and recordings, and a volume in percent, up to 200%. The slider turns yellow
  above 100% and red above 150%. Clipping is written to the log, and Master's percent is red if
  the sound clipped just before Options opened.
- **Disks and tapes**:
  - **HFE disk images**: `.hfe` files from HxC and Gotek (FlashFloppy) drive emulators open in
    any drive and save back as HFE with every track as recorded, including protections and weak
    sectors. A TR-DOS disk opens on the Pentagon, a +3 disk on the +3.
  - **Disk drive door**: on Beta Disk machines, a drive's door can be opened and closed with the
    disk inside, for programs that check it - from the drive's menu, the Disk Manager or an
    assigned key.
  - **PZX tapes**: `.pzx` images open like any other tape. Pulse polarity is kept, so loaders
    that depend on it work.
- **Bezel**: three new cabinets - Sony PVM, Commodore 1084 and Philips TV. Each cabinet keeps
  its own settings, and Dark room shows it in a dim room. The Sony PVM's tally lamp lights red
  while a video is recording.
  - Zoom works separately horizontally and vertically and zooms toward the center. With Full
    width, a curved look bends the whole glass, Stretched Edges too.
  - Bezel settings: Backdrop puts carbon fiber, sci-fi hexagons with a moving red light, or your
    own picture behind the cabinet; Frame starts with the hexagons, Themed Frame with carbon.
  - **Overlays**: View > Display > Bezel > Add Overlay... places your own PNG over the picture -
    a frame, a TV, a room - and finds its transparent screen area automatically; magenta counts
    as transparent too. Position the screen by dragging it over the picture, as in OBS; the
    window updates immediately.
- **Borderless Window**: View > Borderless Window (also in the right-click menu, or
  Shift+double-click on the picture) shows only the picture, with no title bar, edges or bars,
  for capture in OBS. Drag the picture to move the window, drag its edges to resize it. Turned
  off, the frame returns around the picture in place. Dragging the picture also moves the framed
  window while the mouse is not grabbed.
- **Crisp Text**: View > Crisp Text (Alt+C) redraws the small text of e-zines, newspapers and
  programs (letters 4 to 6 pixels wide) with sharper hand-drawn letters for each font,
  NextZXOS's included. On the Next it reads only the ULA screen and the tilemap, and on TSConf
  it skips tiles and sprites, so game graphics are not replaced by letters. For reading, not for
  games; off by default.
- **Video length and fades**: `--video-duration 5:00` (or `15000f` frames) limits each video to
  that length, and `--video-fade both` fades it in and out over 2 s (`both:3`: 3 s), including
  the sound; the fade-out needs `--video-duration`.
- **Stutter in the log**: when frames reach the window late, the log reports it at most once a
  second, and whether the emulation or the window caused it. With `--bench`,
  `--bench-frames FILE` writes each frame's time and prints the slowest.
- **Keyboard ghosting**: as on a real Spectrum, holding three keys at three corners of a
  rectangle in the key matrix makes the fourth read as pressed, following each machine's
  keyboard wiring. Options > Input > Keyboard > Ghosting turns it off, or off only in netplay
  (the default).

### Changed

- **Disks load faster**: with Fast Disk Access on (the default), TR-DOS and +3DOS waits for
  seeks and motor spin-up are shortened and sectors are read at once, so disks load several
  times faster.
- **Drive lights**: the selected drive's light is yellow while its motor runs or its head steps,
  in the status bar and on the picture, and shows the current track, also after the head stops.
- **Fast Forward**: the window shows at most one frame per display refresh, using far less CPU
  and GPU at x16.
- **Composite and RF**: Color carrier follows the machine by default, so only a 48K's color
  pattern crawls. A 48K picture now looks like a real one: fine black and white detail stays
  sharp, and flat colors get fine diagonal dots that crawl right at the Crawl speed, slower on
  white. Screen files now show under Composite and RF too, and a look's animation continues
  while the machine is paused.
- **Border**: on a ZX Spectrum Next, ZX Evolution or ATM Turbo 2+, View > Border > Allow Smaller
  Sizes allows any border size, including smaller ones.
- **Right-click menu**: Always on Top and Menu Bar are always shown, with their checkmarks.
- **Snapshots from someone else**: a disk or tape inside such a snapshot is saved through the
  Save dialog with its old name, since the snapshot can name any file on your computer. A Next
  snapshot that names an SD card or a folder other than the machine's asks before inserting
  them, since its program can change those files. Your own quick saves and autosaves load
  without asking and save in place.
- **`--video-out` with automatic start on** (command line or Options) sets the file the
  recording goes to, and no longer starts recording at launch. Later recordings go next to it.
- **Updates**: a development build that updates to a release stays on the Development channel
  and keeps getting the nightly builds.
- **Smaller downloads**: the Windows and Linux packages no longer include debugging symbols.
- **32-bit Windows build**: needs a Pentium 4 or later (SSE2).
- **The Debugger**: in the DUMP, typing two hex digits into a byte writes it and moves to the
  next byte. *(reported by Liniya)*

### Fixed

- **Broken or malicious files**: a bad snapshot, tape, archive, label file, bezel or keyboard
  skin, drive sound pack, or data from a netplay player no longer crashes or hangs the program.
- **Disks**:
  - **+3 head speed**: with Fast Disk Access off, or under a program's own loader, the head
    steps at the rate +3DOS sets, 12 ms per track, instead of far too fast.
  - **Beta disk side**: a read after a seek with verify no longer returns data from the other
    side of the disk.
  - **Beta disk motor stops**: when a program stops the motor between loads, as many demos do,
    reading continues where the head was instead of seeking to track 0 and back; the same for a
    game resumed from a save made at that moment.
  - **Disk controller timer**: the +3 and Beta disk controllers' timer no longer overflows about
    2 s after a command while the drive is idle.
- **IDE in snapshots**: an .szx keeps the selected IDE device, master or slave; before, it
  always loaded as the master.
- **Next programs with long names** start when opened: typing the start command no longer times
  out and leaves a key held.
- **Window**:
  - **Bezel off**: removing a bezel restores the window, and View > Size and Options' Scale work
    every time after it. *(reported by ZXLion)*
  - **Toolbar in fullscreen**: clicking its arrow no longer freezes the toolbar or leaves it
    empty, and the arrow lists the buttons that do not fit. *(reported by Volutar)*
  - **Docked keyboard**: when the window is restored from the taskbar, the keyboard under it no
    longer flashes a blurred top-left corner. *(reported by Volutar)*
  - **Fullscreen after minimizing**: after minimizing and restoring, the picture no longer
    freezes.
- **Sound in video recordings**: no longer distorted in busy scenes of some Next games; the
  recording has the same sound as was played. *(reported by Alfest)*
- **Saves while recording a video**: on Windows, a game saving to a folder card or disk updates
  its file during recording. *(reported by Alfest)*
- **Covox and Soundrive louder**: at full scale they now match the AY's full output on every
  machine, as on a ZX Evolution board; before, they were a quarter of that. *(reported by
  djdron)*
- **Clock memory**: a machine with a clock or a SMUC and no saved settings of its own starts
  with empty clock memory, not the previous machine's; a machine without a clock, such as the ZX
  Spectrum 48K, no longer saves a CMOS file.
- **Pentagon at overscan**: switching to it from a ZX Spectrum 48K or a Next no longer crashes
  the emulator.
- **32-bit build and the CPU clock**: it no longer saves the CPU clock 1 Hz lower each time it
  saves a machine.
- **`--bench` and the Debugger**: a `--bench` run no longer shows the Debugger's Screen, Sound
  Chips and other detached panels.

## 2026.11 - 2026-11-30

### Added

- **Display, with CRT looks**: the Shader list of Options > Video is Display, and View > Shaders
  is View > Display.
  - **CRT looks**: Home TV, Home TV (composite), RGB monitor, Commodore 1084S, Sony PVM, Tridot
    and Xpixie - one tube of beam, mask, glow, afterglow, signal and screen, its mask as fine as
    the tube's own or a set number of screen pixels. A new installation starts with Sony PVM.
    *(beam divergence and Tridot's settings by Volutar)*
  - **Composite, RF and SECAM input**: a PAL picture as a set decodes it - fine patterns take on
    color, standing with a 128K's carrier and crawling with a 48K's (a setting, the same for any
    machine), and Chromatrons Attack shows its picture. Under Input in a look's settings; every
    look but Home TV (composite) starts on RGB. Phase (P1 - P8) and Field order are what a 128K
    picks at power-on. *(fitted to NEO SPECTRUMAN's photos of a +2)*
  - **Scanlines**, beside None: plain lines with a hard or a soft dot, a line of the picture at
    any window size.
  - **A sheet of knobs** for a look with settings - the gear beside the list, or
    View > Display > Settings: each move shows on the picture at once and stays with the look,
    and Save as preset makes a look of your own.
  - **Flat screen** (View > Display), on at first, keeps every look flat, with no curvature or
    corners; moving one of those knobs turns it off.
  - The older shader files are under Display > Legacy shaders (deprecated), to be removed in a
    coming release; a config naming one then opens the nearest CRT look.

- **Bezel**: a monitor's cabinet around the picture - View > Display > Bezel and
  Options > Video. Frame is a slope around the screen with the picture's reflection in it,
  Themed Frame the same in the window's own color; Dark Monitor and Beige Monitor add a cabinet.
  Settings... sets its depth, rim, corners, reflection and zoom while you look, and it follows a
  curved screen. Cabinets of your own: `res/bezels/README.md`.

- **Robik**, the 48K clone from Cherkasy:
  - Its V03 ROM with Cyrillic, its 11 extra keys with a keymap for them, its own frame and
    screen-write wait. Options > Machine, Board: shadow RAM under the ROM, BRIGHT as the factory
    board or two levels, and the thin lines at cell edges most boards show. *(timings measured
    by Mikhail Sudakov and AlexZor)*
  - Memory 128 KB is the board its owners upgraded, with the Pentagon 128's paging and ROMs; a
    PSG and the Kempston mouse can be fitted.
  - **Robik** and **Robik (Full-Size)** in the Virtual Keyboard, with its logo and power light:
    its extra keys are its own, its cursor block is the Kempston joystick, its two RES keys
    reset the machine together.
  - On a Mac the C and L keys that sit on its case are the right Command tapped alone and the
    right Option. A keymap file can keep keys for one system under `[macOS]`, `[Windows]` or
    `[Linux]`. *(reported by Pavel Druzhinin and Mikhail Sudakov)*

- **The picture and the room around it**:
  - **Integer Scale** (View and Options > Video): in fullscreen and in a maximized or resized
    window the picture keeps a whole number of pixels per dot, the largest that fits.
  - **Letterbox side fill** (View > Side Fill): the screen itself, blown up and blurred, behind
    the picture, its edges carried out into it.
  - **Sharp Stretched Edges** (Side fill settings, Blur at Off): the picture's edge dots run on
    to the window's edges as they are; with Border + Stretched Edges a loading border fills the
    whole screen.
  - Under a Display look the side fill is as bright as the picture, Stretched Edges carries its
    scanlines and mask on with no seam, and the fill shows past round corners. *(reported by
    Volutar)*

- **Sound through the machine's own board**: Options > Sound, Stereo and Filters; the filter,
  Low cut and High cut also under the Mute button's arrow and in the right-click menu. By
  machine, each sounds as its board does - the 48K's ULA and small speaker, a TV on the aerial
  input, the +2A/+3's mixer, the ZX Evolution's filter, the Scorpion's and the ATM's coupling
  capacitors; or one filter for all, a piezo sounder or a 5 kHz low-pass for PWM beeper music
  among them. No filter by default. PSG stereo and one Separation serve every machine, and a
  machine can keep its own stereo and filter on the Machine page; a filter picked in the menus
  is for every machine, the running one too. Enabled is now Emulate sound.

- **Keymap By machine**, the default (Input > Keymap, Options > Input): the Robik takes the
  Robik's keymap, the ZX Spectrum 48K the 48K one, every other machine ZX Spectrum 128K. A
  keymap named after a machine of your own (`My Scorpion.map`) is taken by it.

- **The mouse**:
  - The pointer hides itself after 2 seconds still over the picture, in a window and in
    fullscreen; View > Auto-Hide Pointer turns it off.
  - A double click on the picture toggles fullscreen, and Options > Hotkeys has a Mouse column
    where the clicks and the wheel (middle click, Alt+wheel) can be set. *(requested by
    Volutar)*

- **Screen files open**: a `.scr` (6912 or 6144 bytes, or 6976 with a ULA+ palette) or a Hobeta
  screen, opened any way a file opens, is shown over the paused machine with its border and
  FLASH until a key or a click; the machine goes on as it was.

- **Wi-Fi on the ZX Evolution (TSConf)**: ZiFi, the board's ports for an ESP-01 module:
  Options > Machine, ZiFi: ESP-01 (emulated), not connected at first, on the computer's network;
  the ZiFi client and ESP probe 2 run on it. A snapshot keeps it.

- **Disks and cards** in Options > Machine:
  - **SMUC 2.x**: the home-made boards whose ports answer outside TR-DOS too, as Z-Player and
    Demeter expect.
  - **Z-Controller SD card** on the Pentagons and the Scorpions: ProfROM 4.xx.38 and later reads
    it in its navigator, FATALL copies files to and from it.
  - **esxDOS 0.9.0** for the divMMC, in the EEPROM of a new configuration; an existing EEPROM
    keeps its esxDOS, and 0.9.0 is in divMMC, Firmware and New esxDOS Folder. Bundled with the
    permission of Papaya Dezign.

- **Always on Top** (View): the main window stays over other programs' windows; off in
  fullscreen. *(reported by Volutar)*

- **60 FPS video**: Options > Video, Recording. 50/60 FPS, the new default, records a Next in
  its 60 Hz modes at 60 and every other machine at 50.

- **Debugger sessions and labels files**:
  - Save session and Load session (`.xdbg`) keep the labels, data marks, comments and
    breakpoints together, and the machine with its tape and disks as Options > Debugger says. A
    session is a text file, one line a thing; old memory maps (`.xmap`) still load.
  - Load labels reads SjASMPlus's SLD, with DeZog's `WPMEM`, `ASSERTION` and `LOGPOINT` as
    breakpoints, SkoolKit control files and ZX Spin symbol files. The format is in
    `docs/debugger-format.md`.
  - A `DB`, `DW` or text row ends where its statement does, as in an assembler's source, and a
    labels file can give each statement's length (`db :9000 7*4`); the ROMs' tables are cut as
    Richard Dymond's and Paul Farrow's disassemblies have them.
  - Comments of several lines: `\n` where a line ends.

### Changed

- **The ZX Spectrum Next runs faster**: games and demos 3-37% and a few percent more since, the
  DMA-driven ones and those that play sampled sound through the copper the most (BattleTanks
  about half as fast again); the heaviest DMA demos keep full speed on a Steam Deck. The Linux
  and macOS builds are now profile-guided, as the Windows ones are. *(thanks to nodeus for the
  report and the measurements)*

- **A ZX Spectrum Next program starts whatever card is in the slot**: a `.nex` or `.snx` runs on
  a card of its own, System/Next and the program's folder; what it saves goes into its folder.
  Eject puts your card back.

- **Lighter on the computer**:
  - Starts faster: on Windows the window is up about half a second sooner, and a folder opened
    as a hard disk or a card is read only on a machine that has that drive. A compiled shader is
    kept between runs, and one that has to be compiled is built beside the picture.
  - Less CPU at normal speed while the machine is silent and no gamepad is connected: a 48K at
    its prompt takes about a quarter less.
  - The virtual keyboard draws faster.

- **Plainer wording**: tooltips, notes in Options and messages say in plain words what a setting
  or a message is about, and take no more room than before. The user manual is rewritten the
  same way, and its Russian, Ukrainian and Spanish translations are made anew. Renamed:
  Options > Application, Last machine used; the input overlay's sources Auto: replay or your
  keys and What you press; the Cheats window's POKE button.

- **ZXM-Phoenix is the real board now**, revision 08.1, from its schematics and firmware: its
  own frame and a border that changes every eight pixels, so demos written for it draw their
  border pictures right; NemoIDE, SD card, clock, TurboSound, 128, 1024 or 2048 KB, and a turbo
  that drops to 3.5 MHz in TR-DOS by itself. BIOS 5.03 is still there as `phoenix.rom`.

- **The Scorpion ZS 256 Turbo+ comes with ProfROM 4.44** (LW's, the SMUC build), with its
  navigator, FAT32 and SD card support. ProfROM 4.01 stays in the ROM folder.

- **For shader authors**: a shader file can hold several passes, with parameters, textures and
  earlier frames, under the names slang shaders use (`config/shaders/README.md`); the format may
  still change. A shader that does not compile stays chosen, and the Error: check the log button
  beside the Display list shows its errors.

- **Smaller changes**:
  - Options > Appearance shows and hides the menu bar, toolbar and status bar, Always on top and
    Auto-hide pointer; Configure indicators has a window of its own there.
  - Options opens where it was closed, in this run and the next. *(requested by Volutar)*
  - Next and Previous Tape or Disk replace Next and Previous Side in the Media menu, naming what
    the key turns over, grayed with no other side. *(reported by Volutar)*
  - Slow Motion and Fast Forward keep the overclock. *(reported by Volutar)*
  - The virtual keyboard's title names its skin, and the status bar's joystick and mouse tips
    say what they are doing.

- **The Debugger**:
  - The DUMP and FDD panels show the cursor in the text column too, and typing there writes text
    in the code page picked. *(reported by Liniya)*
  - ROM labels of the 128K and +2: the +2 editor ROM has nearly every name of the 128K's, the
    address tables show as `DW` with names, and the keypad and TV tuner code is named. *(thanks
    to Paul Farrow for his Spectrum 128 ROM disassemblies)*
  - The breakpoint list is saved as `brk` lines (`brk :8000 exec if "A==#FF"`); lists saved
    before, and a `bpx.ini` of `x0=`, `r0=` and `w0=` lines, still load. The ROM lists moved to
    `config/rom-labels`.
  - Show Labels off takes the names out of the instructions too. *(reported by Volutar)*

### Removed

- **`-p` and `--profile` on the command line**, the old name of `-m`. `-m` still takes the name
  a profile went by.

### Fixed

- **Windows come back on a screen**: one closed on a monitor that is no longer there opens on
  the main screen, and one closed on a monitor left of or above the main one opens there again,
  and the Debugger moved by hand no longer opens a title bar lower. *(reported by Serdjuk)*

- **A quick save comes back under its own game**: another program's finished tape left in the
  deck no longer takes over the title and the next quick saves. *(reported by Volutar)*

- **Disks**:
  - Protected FDI and TD0 images load: ANAMORIG and Gallows start. *(reported by Alexey
    Boldyrev)*
  - A disk write the program sends no data for leaves the disk as it was, as on a real Beta disk
    interface. *(reported by Alexey Boldyrev)*
  - TR-DOS disks of up to 1 MB (128 cylinders) open, read, write and save whole. *(reported by
    Alexey Boldyrev)*
  - The Satisfaction demo loads every part. *(reported by Faster)*
  - Short names on a folder card or disk end in `~1` when 8.3 cannot hold the long name, as
    Windows makes them.

- **Hard Reset clears the memory on every machine**, as it says it does, and a switch to another
  machine no longer shows the old one's screen. The magic button on the Scorpion, the Pentagon
  and the other clones works every time from 128 BASIC, and ProfROM 4.44's shadow monitor opens
  on it.

- **Pentagon border and multicolor effects on the ZX Evolution**: the border meets the paper
  where it does on a real Evo, and Across the Edge and RAGE show their pictures whole on TSConf.
  *(thanks to Wally for checking on a real ZX Evolution)*

- **Hard disks**: Demeter finds the drive, and a write to a NemoIDE or a SMUC no longer changes
  the Pentagon's border, nor a NemoIDE's the memory paging.

- **The file dialog** on Windows shows every local drive at once, even with a network drive that
  does not answer; it keeps its size and the width of its places list between runs *(reported by
  Liniya)*; and its name hints are back in the legacy builds *(reported by Volutar)*.

- **Video recording** keeps the machine's frame rate and pitch with VSync on, and stays in step
  when a Next switches 50/60 Hz.

- **A grabbed mouse stays in the window**: fast moves no longer let the pointer slip out.
  *(reported by Alexey Boldyrev)*

- **OTLA turbo tapes load with Auto play** again (River Raid+, Crazy Cars II+).

- **macOS: the right Shift, Control and Option** are keys of their own, so the 48K and Robik
  keymaps have Symbol Shift there, and both Shifts together give extended mode.

- **Windows**: the picture no longer freezes for up to half a second when a device is plugged in
  or removed, and menus appear whole. Checked items on Windows 10 show the tick alone.
  *(reported by Volutar)*

- **The ZX Spectrum Next** no longer slows to a crawl when a program sends to the Wi-Fi module
  faster than it listens, and a .pok poke into a page lands in that page.

- **Snapshots and replays**: an SZX of a Profi, a Phoenix or a Scorpion ZS 256 Turbo+ in turbo
  goes on exactly as taken, and a playing RZX is left alone by the cheats.

- **Frame skip is no longer offered on a fast computer** after a snapshot's notice was left
  open. *(reported by Volutar)*

- **Smaller fixes**:
  - The picture of File > Resume Last Session can be clicked without the menu closing,
    File > Reload after a quick load opens the game the title names, and a palette changed while
    paused shows at once. *(reported by Volutar)*
  - The arrows of a keyboard player no longer move around the Gamepads window, and the wheel
    over a list in Options > File types scrolls the table. *(reported by Volutar)*
  - A tape being recorded is asked about at exit; Import and Reset to defaults in Options take
    the Recent list too; Options windows open at full width the first time; the hard disk's
    Properties show the image's path as a tip again.
  - A program that turns ULA+ off gets the plain colors back, a Hobeta screenshot loads back,
    and the virtual keyboard fills its window at every size.
  - Linux: the legacy zx-rf-artifact shader works with Mesa drivers, the aperture grille and
    shadow mask ones with OpenGL ES.

## 2026.10.1 - 2026-11-13

### Added

- **The Gluk clock on the Pentagon** (Options > Machine > Clock): Gluk Reset Service shows the
  time and date, and Reset+S opens its CMOS Setup. The Pentagon 1024 SL has it on the board.

### Changed

- **The Pentagon 1024 SL starts Gluk Reset Service on reset**, as the board does, so Reset+S
  and the other Gluk keys work there; a new machine's clock shows in Gluk at once, and the
  programs Gluk starts run at 3.5 MHz until W picks Fast. *(reported by Lis)*

- **Gluk Reset Service 6.61** on the Pentagons, in place of 6.3R.

### Fixed

- **A build from the Nix flake, or from a plain `cmake ..`, has DeZog and OpenGL** (shaders,
  the side fill) like the downloads, and takes Qt 6 when it is there. *(reported by nihirash)*

## 2026.10 - 2026-11-12

### Added

- **A build for Windows 11 on ARM** (`win-arm64`), for Snapdragon and other ARM64 computers: it
  runs natively, 1.5 to 2 times as fast as the x64 build there, and an x64 or legacy copy on
  such a computer offers to switch to it. *(thanks to Loccy for the way to build it, a fix and
  the test on his Surface)*

- **A game that snows says so**: on the 48K, 128K and +2 the picture dims under falling snow and
  a message tells what ULA snow is. **Turn Off for Now** takes the snow away; while it
  snows, a snowflake blinks in the corner. Snow notice in Options > Appearance.

- **Screenshots**:
  - At the machine's own size by default: Scale x1 saves 256×192 with as much border as the
    Border slider shows; x2-x4, or Source: Screen through the shader, in Options > Video.
  - Named after the game: `%image %n` saves `Tetris GB 001.png`, `Tetris GB 002.png`.
  - Screenshot to Clipboard: Ctrl+F7 (Shift+F7 in Classic).
  - Screenshot Series counts the machine's frames, and SCR and Hobeta are saved only where
    the screen is the ZX one.

- **Frame skip** (Options > Video): on a computer too slow for the machine a frame is left
  undrawn now and then, so the game and its sound keep their speed. Xpeccy+ offers it when
  the machine falls behind.

- **Next Side (Shift+F3) and Previous Side** put in the other side of the tape or disk in use,
  from the Media menu, the Tape Player or the Disk Manager. The next tape of a set can be
  turned off (Autoreverse), for a game that loads its levels from side B again and again.

- **NeoGS**, NedoPC's General Sound card: the General Sound row in Options > Machine is None,
  Original or NeoGS, and the ZX Evolution machines come with one. *(reported by ZXLion)* Its
  SD card and MP3 chip are not emulated yet. The General Sound mixes its sides as the card
  does, with a Separation setting, 75% at first.

- **Folder cards and disks**:
  - Refresh (Media > SD Card, the divMMC's cards, Media > Drives) puts files added, changed
    or deleted in the folder into the running machine, with no Hard Reset.
  - A light for the SD card in the status bar on the ZX Evolution and the Next; a click
    opens the SD Card menu.
  - A folder SD card is read only by the machines with the slot, so switching to another
    machine no longer waits for a big folder. *(reported by Volutar)*

- **Debugging from VS Code with DeZog**: breakpoints on the lines of your source, stepping,
  registers, memory and banks, while the program runs in Xpeccy+. DeZog port in Options >
  Application, or `--dezog`.

- **ROM labels in the Debugger**, with no file loaded and on the clones' ROMs too: the 48K
  BASIC (from Richard Dymond's Complete Spectrum ROM Disassembly, after Logan and O'Hara's
  book), the 128K editor, the +2 and all four +2A/+3 ROMs (from Klive IDE by Istvan Novak),
  the +3DOS calls and TR-DOS (from Marcos Cruz's TR-DOS Disassembled).
  - System variables are named too: `LD HL,(CH_ADD)` (Options > Debugger > System
    variables).
  - The ROMs' data shows as data: the font as `DB`, keyword and message tables as `DC`.
  - A name can carry its system, `BASIC48.LD_BYTES`. Your own labels win, and Options >
    Debugger turns these off.

### Changed

- **Faster on the same computer**:
  - Sound is made on a CPU core of its own: up to a quarter faster with two cores or more, a
    third to a half with TurboSound FM, the SAA or General Sound, with the same sound.
  - The Windows builds are laid out by a profile of real programs: 6-14% faster, the Next
    up to 1.7 times.
  - The General Sound costs far less: Fast Mode on the ZX Evolution runs as fast as without
    its NeoGS, a 128K with the card 2-3 times faster.

- **The keyboard types what is printed on the keys**: Shift+`;` gives `:`, Shift+`/` gives
  `?`, whatever the system's layout; letters and digits stay the Spectrum's for games.
  Typing: Key Positions in Options > Input turns it off.
  - In Modern, Ctrl with a letter is always Symbol Shift: F3 and F2 open and save, Options
    is on Alt+,.
  - Two keymaps, ZX Spectrum 128K (the default) and ZX Spectrum 48K; the right Shift and
    Ctrl are Caps Shift and Symbol Shift too, and `` ` `` is EDIT.

- **File > Resume Last Session shows the save it will load**: its picture, the game and the
  time. **File > Recent** opens a file with one click or its number key; a game's saves are
  under its arrow, and a Recent Files hotkey (no key at first) opens the list over the
  picture.

- **A snapshot opens on the machine it was made for**: a `.z80` on the model it names, a
  snapshot taken in the 128K menu on a machine with that ROM, a `.sna` on a +2, +2A or +3
  when it tells which. Ask in Options > File types asks whenever there is a choice.
  *(reported by ZXLion, who also tested it)*

- **The ZX Spectrum Next**:
  - Games and demos 20-50% faster, and idle in NextZXOS it takes about a third of the host
    CPU it took, with the same picture and sound.
  - Options show what NextZXOS has set (joysticks, mouse, sound, timing...), as its own
    Settings menu does; settings the Next sets itself are no longer offered.
  - Its F-keys work as on its PS/2 keyboard: F3 50/60 Hz, F4 reset, F8 CPU speed, F9 and
    F10 its NMI and DRIVE buttons; keys that are hotkeys reach it with Grab Keyboard on.
  - Memory can be 1 MB or 2 MB.

- **The file dialog** keeps its sort and view between runs, has one Disk type (a disk opened
  there goes into drive A), and lists a folder of tens of thousands of files in seconds.

- **Options and menus**: a click on a check box's name or hint toggles it; Advanced settings
  is a button again; the Disk row is now Floppy disk; Machine > Reset and Input > Gamepads
  act on a click in the menu bar (not on macOS).

- **Cheats**: a TOSEC image finds its game's `.pok` by the name without its `[tags]`, an image
  in a folder of thousands opens without a pause, and `--poke "Lives=35899,0"` fills the
  Cheats window from the command line. *(thanks to Volutar for finding the pause)*

- **TSConf runs the TS-BIOS of 2024**, with the CPU cache, the 1024K mode and the INT offset
  in its setup.

- **The Debugger**:
  - Decimal numbers: a toolbar button and Ctrl+Shift+H switch hex and decimal, and a tip
    shows a number in hex, decimal and binary (Number tips in Options > Debugger).
  - Addresses carry their hex sign, `#8000`; a number typed without one is decimal, and in
    a condition a leading 0 is no longer octal.
  - The tips of INT and IM show where an interrupt goes; NMI has a signal of its own.
  - DUMP selects as a text editor does, copies as hex, `DB` lines or text, and saves the
    selection; its text column is CP437 by default.
  - Delete breakpoint in the Breakpoints list's menu, and Del there.
  - The FDD panel has a code page, the CPU panel fills its column, the Stack panel is
    narrower, and the Watcher shows 16 bytes a watch in the Debugger's font.

### Fixed

- **The Kempston mouse**: it works on the +2A and +3, and its left and right buttons are the
  right way round on every machine (untick Swap buttons if you ticked it for that).
  *(reported by Alexey Boldyrev)*

- **The Scorpion ZS 256's Kempston joystick** reads nothing pressed after a disk access, and
  Kempston 8-bit is not offered there: the board's port has no Fire 2 to Fire 4.
  *(reported by Alexey Boldyrev)*

- **Copy-protected +3 disks**: Chase H.Q. and the other protected +3 games in `.dsk` images
  load and run, and such a disk saves back as it was. *(reported by theretroman82)*

- **48K and 128K snapshots run on the +2A and +3** instead of resetting the machine.

- **Tapes**: the Tape Player lists the tape that went in while the machine ran, and Auto play
  no longer starts and stops the tape every frame in a game that reads its keys like a
  loader (Overlander). *(reported by Volutar)*

- **The ZX Spectrum Next**: a big folder or a snapshot no longer stalls on the SD card, a
  reset it makes itself returns to 3.5 MHz as its button does, and = types =.
  *(thanks to Volutar for finding the stalls)*

- **Gamepads**: Tab can be bound, and Shift or Ctrl bound to a keyboard player no longer
  presses Caps Shift or Symbol Shift too (Windows).

- **Folder disks**: Read-only now covers every folder in use, and `.lnk` files, NextZXOS's
  links too, are on the disk as files (Windows).

- **OK or Apply in Options leaves the running program as it is**, and the Custom palette of
  the TSConf setup no longer gives a black screen.

- **Linux and the styles**: fullscreen with two screens at one place (a docked Steam Deck),
  no text cut in Options, no bright blue in Hotkeys on a dark desktop theme, and no submenu
  arrow running into its name.

- **Cheats**: unticking one no longer writes old bytes into a game loaded again, and a `.pok`
  named on the command line is kept.

- **Breakpoints follow the CPU's bus cycles and lose no hit**: Read no longer stops on an
  opcode fetch, Interrupt stops only on an interrupt the CPU takes, overlapping breakpoints
  each get theirs, and Step Out on a RET stops.

- **Smaller fixes**: key 8 on the dark Next skins of the virtual keyboard is a solid block
  *(thanks to Volutar for the fix)*; in the Debugger a breakpoint's screen dump saves the
  screen shown, the Watcher's memory rows change while the machine runs, and the dumps paint
  every line after a panel grows.

## 2026.9 - 2026-11-02

### Added

- **ZX Spectrum Next snapshots**: File > Save writes the whole Next as an SZX, with its
  ESP-01, so quick saves, autosaves, Resume Last Session and RZX recording work on it too.
  The SD card stays out of the file: loading puts the same card back and says so when its
  files have changed since. Saving a Next as .sna or .z80 says to use .szx.

- **Update check**: once a day the program looks for a newer version, on the releases or
  the development channel, and shows what is new since yours. Help > Check for Updates asks at
  once; how often, and which channel, is set in the same window or in Options. On Windows
  and with the AppImage, **Update** puts the new version in place of the old one; settings,
  machines and the files you changed are kept.

- **Quick saves per game**: F5 keeps the last 20 saves of each game, with its tape and
  disks as they were; F9 loads the newest, Shift+F9 opens Save History to pick another or
  clear old ones, and Undo Quick Load moves to Ctrl+F9. The game is the one that runs -
  opened, or started from the tape or drive A - until a reset or another machine. On exit
  the machine is saved in the game's folder for File > Resume Last Session, and every few
  minutes if you like. *(requested by Volutar)*

- **Snapshots with their media**: File > Save can put the tape and the disks, +3 ones too,
  inside an SZX; the Save dialog offers it as a type and remembers the pick, and the first
  time asks. Opening one puts its tape and disks in, unless Options > Saves says not to;
  a disk brought back unsaved, or without its file, asks to be saved.
  *(requested by Volutar)*

- **Images in archives**: a snapshot, tape or disk opens from a .zip, .gz or .7z; with
  several images in it, a list asks which. The drive and tape menus offer the archive's
  other sides and disks. *(requested by Volutar)*

- **Other sides beside an image**: the tape and drive menus also list the other sides,
  tapes or disks of a set lying in the same folder, found by their names - Side A and
  Side B, Tape 1 of 2, game_a and game_b - and one-image archives beside it. The file name
  in the Tape Player and the Disk Manager drops the same list down. An empty drive B offers
  the disks of drive A's set. *(requested by Volutar)*

- **VSync** in Options > Video: no tearing, and a machine close to the screen's rate runs
  at it, so motion is even - a Next at 58.15 Hz scrolls smoothly on a 60 Hz screen, a
  Pentagon on a 50 or 100 Hz one. Off by default. *(thanks to Volutar)*

- **The window can be maximized and resized**: at any size other than its scale's, the picture
  is fitted as in fullscreen, with more border at the sides; the window starts as it was
  closed, maximized or at its own size.

- **Side fill**: the room beside a fitted picture can show its edges or its reflection,
  blurred and dimmed, instead of black - past the border, or from the border size chosen
  (View > Side Fill); how soft and bright, in Options > Video.

- **Heat map** in the Debugger:
  - a Heat Map window (Tools > Heat Map) that follows the machine while it runs;
  - All, mixed and All, by count show the three counters at once in mixed colors;
  - Pages lists the pages the program touched; the CPU view names the page in each window,
    and on the ZX Spectrum Next has eight 8K slots;
  - divMMC's memory and the Next's layer 2 over banks 5 and 7 are counted, and the CSV
    names each memory area.

- **Klava** in the Virtual Keyboard: the 58-key keyboard of many Spectrum clones (Delta-S,
  Profi, Scorpion and others), worn, with crooked, yellowed caps, or clean as Klava
  (Washed). By machine shows it on the clones. Skins of your own in the `vkbd` folder of
  the settings are in the Skin menu too. *(thanks to Volutar)*

- **Faster and Slower**: Shift+Num++ and Shift+Num+- step the whole machine through 1/8, 1/4,
  1/2, normal speed, x2, x4, x8 and x16, with its sign in the corner. Fast Forward goes up to
  x16. The Overclock slider and its keys, Overclock Up and Overclock Down (Alt+Num++ and
  Alt+Num+-), only speed the CPU up now. *(requested by ZXJaggedGaming, thanks to Volutar)*

- **Dumps of any memory page**: the Debugger's Save dump and Load dump take a source - the
  CPU's 64K as before, or a RAM, ROM, divMMC or Multiface page, paged in or not, and the
  pages after it. *(requested by AlexZor)*

- **The menu bar can be hidden**: View > Menu Bar. The toolbar hides with it, as in
  fullscreen. Hold the pointer at the top edge of the window and both come down over the
  picture; a thin strip there shows at once that the pointer is in place. The right-click
  menu can bring the menu bar back too. Here and in fullscreen the bars stay a moment
  after the pointer leaves them. *(thanks to Volutar)*

- **The mellow palette**: softer colors, each kept near the classic one, easier on the eyes.
  Pick it in View > ZX Palette. *(thanks to Volutar)*

- **Pause in menus**: the machine waits while a menu of the window is open - the menu
  bar, the right-click menu, a toolbar list - and goes on when it closes. On by default;
  the volume slider does not stop it.

- **Resume by input**: after Pause, a key, a click in the picture, a click on the Virtual
  Keyboard or a pad button lets the machine go on. The key and the pad reach the game.
  Off by default.

- **RZX playback sign**: while an RZX plays, a green triangle blinks next to RZX in the corner of the
  picture. The Record Video and RZX Record buttons are drawn for the 24 px toolbar.

### Changed

- **New download names**: `win-x64` is the Windows 10 and 11 build (was `win-x64-qt6`);
  `win-x64-legacy` and `win-x86-legacy` are for Windows 7 and 8.1 (were `win-x64` and
  `win-x86`); macOS is `macos-arm64`. A development build named the old way updates itself
  to the new name; an old `win-x64` one becomes the Windows 10 and 11 build.

- **The macOS build runs on macOS 13 and later**, Ventura included.

- **With no shader, a fitted picture stays sharp**: in fullscreen or a maximized window
  every dot keeps one width, only the seams between dots are softened. *(thanks to Volutar)*

- **A fitted picture shows the border up to full**, above and below in a tall window too,
  and not into the overscan unless overscan is the size chosen; a resized window's edge
  moves smoothly. *(reported by Volutar)*

- **The virtual keyboard lights the 128's Delete, cursor and punctuation keys** for
  Backspace, the arrows and . , ; " on the PC; the two keys they press light dimly and show
  on a quick tap too. One Caps Shift lights, not both: the right one for the right Shift.
  *(thanks to Volutar)*

- **Options moved to the Tools menu**, from the bottom of File. The right-click menu keeps it
  at its foot; on macOS it is Settings in the application menu.

- **Pause settings on the Emulation page**: Pause when inactive moved there from
  Application, beside Pause in menus and Resume by input.

- **Save icons say what they do**: a floppy saves, a floppy with a pencil is Save As or
  Export to a new file, two floppies save all changed disks. Storage, the Debugger's FDC
  panel and Copy to disk show a drive.

- **Tidier menus**: under every style the text starts where the System style puts it, and a
  list where one is picked has round marks. Help has icons, and an item or button that opens
  a page in your browser carries a box with an arrow.

- **Fast Mode render** in Options > Emulation is only the frames a second: the choice of how
  a frame is drawn is no longer offered. *(thanks to Volutar)*

### Fixed

- **Files and folders with any letters in their names** (Cyrillic, Greek, Chinese...) open
  and save on Windows 10 and 11, from the menus, the command line and a double-click, and
  the program runs from such a folder. Older Windows: the letters of the system's language,
  as before.

- **A ROM file picked from any folder loads**: a path with a drive letter, or with Cyrillic
  or other letters, is kept whole and survives a restart, and a ROM file that cannot be read
  is reported instead of leaving its bank silently empty. *(reported by AlexZor)*

- **A multi-load game finds its next part on a tape that has run out**: with Rewind at end,
  a load through the ROM goes back to the block the game asks for, not to the start. A game
  with a loader of its own gets the tape from the start with Auto play, after every game
  over; a tape of a set goes on to the next one - Side A to Side B, a game to its Levels
  tape (Narc). *(reported by Volutar)*

- **A loader that borrows the ROM's edge routine loads with Auto play**: the tape no longer
  stops halfway, and after the load it stays at the next level's block. *(reported by
  Volutar)*

- **A two-sided game in one tape file finds side B**: a load through the ROM winds the tape on
  past a block that cannot be the one it asks for. *(reported by Volutar)*

- **Fast loading ends with the load**: a game that reads its keys from a table no longer keeps
  the tape and fast mode running through a long last pause. *(reported by Volutar)*

- **A snapshot taken with the tape run out opens with it run out**, instead of at the start.

- **Another tape or disk goes in without a stall**: a side picked from a set's list, Open
  Tape or a drive's Open no longer stops the picture and the sound for a few frames, and
  auto play reads the next tape of a set ahead.

- **Another side picked from its list is the same game**: its quick saves, gamepad bindings
  and cheat file stay.

- **A Next card given with `--sdcard` is used**: with System/Next on it, the Next starts
  from it and the SD card window no longer opens. A card without System/Next opens the window
  on that card, saying why.

- **The Debugger's dump shows the Next's own pages**: on the ZX Spectrum Next the RAM and
  ROM views show its 8K RAM pages and four ROMs, numbered as in MEMMAP; an edit or a
  breakpoint there lands on that byte. On every machine the page number stops at the last
  page, a page view shows the whole page (the size box is gone), and the right-click menu
  ticks the breakpoints of the byte under it.

- **A Next program's UDP link no longer brings up the firewall prompt**: the link's own port
  opens to the network only with Server on the network.

- **The docked virtual keyboard is as wide as the window** and casts a shadow, as other
  windows do (Windows). *(reported by Volutar)*

- **The signs in the corner of the picture are smooth** on a 100 % screen: their slanted
  edges and letters are no longer ragged. *(reported by Volutar)*

- **View > ZX Palette and Shaders show one tick**: a pick from the right-click menu no longer
  leaves the old one ticked in the View menu. *(thanks to Volutar)*

- **The virtual keyboard no longer leaves Caps Shift or Symbol Shift lit** after Backspace,
  an arrow or a punctuation key on the PC keyboard.

- **A drive in the status bar opens its own tab**: a click on B: opens the Disk Manager on
  drive B, not on the tab it had last.

- **The ZX 48K and ALF TV Game show 48 KB of memory** on the Machine page, not 64 KB.

- **The breakpoint log writes F and F' as two digits**, as it writes A, not four.

- **Building for macOS**: configuring with Qt 6.11.0 or 6.11.1, which crash at start on macOS
  27.2, prints a warning; the bundle installs with a read-only SDL3 from Homebrew.
  *(thanks to DruzhininPavel)*

## 2026.8.2 - 2026-10-27

### Changed

- **Downloads need no curl**: the Next's card and FFmpeg download on Windows 8.1 too,
  and a cancelled FFmpeg download continues where it stopped. *(reported by DruzhininPavel)*

- **The System/Next Card window reads the path**: a card with System/Next on it is used,
  a new folder or `.img` becomes a new card. *(thanks to Volutar)*

- **SjASMPlus `CSPECTMAP` files load as labels**, alongside `LABELSLIST`.

- **The dump shows divMMC's RAM** in a DIV view, 8K at a time. *(reported by AlexZor)*

### Fixed

- **The program starts on graphics with no usable OpenGL**, such as 2010 Intel HD laptops,
  instead of closing; `--no-gl` does the same on purpose. *(reported by Lis)*

- **Fullscreen**: on a second monitor the picture fits that monitor; leaving a fullscreen
  start puts the window back with its title bar on the screen.
  *(second monitor reported by Sergio Neznany)*

- **SjASMPlus labels land on their pages**, and saved labels keep the ones in ROM and
  divMMC. *(thanks to Serdjuk)*

- **The Next debugger counts in 8K pages**: breakpoints, watches and the listing use
  MEMMAP's pages; ROMs and divMMC go by name (`ROM0`, `DIV3`).

- **The debugger follows divMMC**: breakpoints in its memory fire, and the listing, dump
  and MEMMAP show it paged in after an entry point; on the Next also after the Multiface
  NMI. *(reported by janko-jj and AlexZor)*

- **Debugger edits change the byte that is shown**; ROM only with "Allow ROM wr" on.

- **A damaged ZIP for the Next's card** is refused as soon as a file outgrows its size.

## 2026.8.1 - 2026-10-25

### Fixed

- **The ZX Spectrum Next debugger sees the memory the CPU sees**: the listing, dump,
  searches, edits, heat map and physical breakpoints follow divMMC, Multiface, Layer 2 and
  ROMCS overlays. MEMMAP shows and edits all eight 8K MMU slots instead of four 16K windows.
  *(thanks to janko-jj)*
- **The Next's card comes out of the program's own archive reader**: System/Next is
  unpacked inside Xpeccy+ - `.tar.gz` and `.zip` both, with progress, Cancel, and the
  same checks on where a file may land - so making a card needs no `tar`, `unzip` or
  PowerShell on the machine. Windows 8.1, where the report came from, has none of them:
  with an archive beside the program it makes a card now. The download itself still uses
  the system's `curl`. *(thanks to janko-jj; code by DruzhininPavel)*
- **macOS windows close on the first click**: SDL no longer starts a second native video
  event pump just to read gamepads. Qt alone handles the title-bar mouse events; gamepad
  input and hotplug continue to work. *(by DruzhininPavel)*

## 2026.8 - 2026-10-24

### Added

- **The ZX Spectrum Next**, emulated from its FPGA core 3.02.03:
  - the Z80N, layer 2, sprites, the tilemap, LoRes, the copper, the zxnDMA, the CTC, three
    AYs with the DACs and the real-time clock;
  - NextZXOS boots from an SD card of its own, made from the official System/Next release
    (downloaded when you ask) or one you have, and `.nex`, `.snx`, `.sna` and `.z80` start
    through it;
  - Wi-Fi through an emulated ESP-01 that reaches the network through the computer, or the
    UARTs on the computer's serial ports;
  - a ZX Next panel in the Debugger: the registers decoded, sprites, the copper, the layers,
    the tilemap, the palettes and the DMA.

- **divMMC**, the SD card interface, on the 48K, 128K, +2, +2A, +3 and the Pentagons, with two
  cards from images or folders. esxDOS 0.8.5 to 0.8.9 come with it, and New esxDOS Folder
  makes a card ready to fill. Media > divMMC, a toolbar button or a hotkey switches the board
  on and off with a Hard Reset; while it is on, the drives are out of the machine.
  *(esxDOS bundled with the permission of Miguel Guerreiro / Papaya Dezign; thanks to Volutar)*

- **A folder that takes writes**: a folder mounted as an SD card or a hard disk keeps what the
  machine saves, renames or deletes there, and a deleted file goes to the trash. The first
  write asks first; Read-only is in Options > Emulation. Hard Reset reads the folder again.

- **A user manual** in English, Russian, Ukrainian and Spanish: Help > Manual opens it in the
  system's language, with search that works offline. Each release puts it on GitHub Pages too.

- **A ZX Evo panel in the Debugger**: on TSConf the registers decoded, the sprites, the tiles,
  the DMA transfers of the last frame and the palettes; on BaseConf the pager, the ports and
  the palette. It detaches into a window of its own, and TSConf's sprite, tile and bitmap
  layers can be hidden from the picture. *(thanks to Sergei Smirnov)*

- **Spans between two breakpoints**: each keeps its shortest, average and longest time in T,
  and `DT` in a condition stops on one that ran too long. *(thanks to Aleksey Pichugin and
  reddie)*

- **Debugging from a script**: `--bench N` runs a program with no window in every build, ends
  on a breakpoint, and its exit code says whether it ran to the end, stopped or failed.

- **Cheats**: Tools > Cheats turns a `.pok` file's trainers on and off while the game runs,
  and off puts the bytes back. Custom POKEs take an address and a value. The Debug menu is
  now Tools.

- **The Disk Manager shows +3DOS disks**, with Copy to tape, Save as Hobeta and Save as RAW
  as on TR-DOS.

- **Gamepad presets in a click**: Load and the Gamepads menu list the `.pad` files used last.
  *(thanks to Volutar)*

- **View > Border** sets the border size at once, running or paused. *(thanks to Volutar)*

### Changed

- **Faster emulation**: Fast Mode runs three to six times as fast, up to fourteen on TSConf,
  and fast loading takes about a third of the time, with every machine running exactly as
  before. Fast Forward and Fast Mode draw only as many frames as they show (Options >
  Emulation, Speed and rewind), so a video recorded meanwhile keeps its timing.

- **The virtual keyboard** is drawn at the size of its window, sharp at any zoom, with classic
  and white skins of the 48K and 128K keyboards and Next ones, picked by machine or by hand.
  A pressed key lights up, Caps Shift and Symbol Shift lock with a click, and the window
  opens where it was left. *(48K and 128K skins drawn by Volutar)*

- **The toolbar** sizes its icons to the window (Icon Size Auto) and is locked against slips
  of the mouse. Its Fast Forward, Slow Motion and Fast Mode buttons work as their keys do.
  *(thanks to Volutar)*

- **Clearer icons**: the time controls drawn like the on-screen signs, with their speeds, new
  icons for Model, Virtual Keyboard, Keymap, Shaders and Size, light versions on dark styles,
  and icons drawn for 16 px shown at that size. *(thanks to Volutar)*

- **The status bar**: the tape and drive lights are one set, dim when empty, gray loaded,
  green reading and red writing, and the machine name opens the Model menu.
  *(thanks to Volutar)*

- **The breakpoint log** is a file of its own with no clock time in it, so two runs compare
  line by line. The breakpoint editor takes labels and page:offset addresses.
  *(thanks to Volutar)*

- **OK and Cancel** in the windows Options opens: Cancel puts back what the window showed.

- **Rewind at end** is on in a new configuration.

### Fixed

- **Tapes load more reliably**: fast and flash loading take tapes they used to fail (The Eye
  of Vartan, Chromatrons Attack, Action Force 2, Rick Dangerous, Loco-Motion), TZX pulse
  blocks follow TZX 1.20 (Moonlighter), and auto stop ends where the load does. The tape no
  longer starts or runs on by itself between loads. *(Loco-Motion reported by Volutar)*

- **Tapes play at their real speed** on the 128K, +2, +2A and +3; they ran 1.3% fast.

- **No old sound after Fast Mode, a rewind or a load**. *(reported by Volutar)*

- **FLASH no longer strobes** under fast loading and in Fast Mode. *(reported by Volutar)*

- **Fullscreen**: Options stays in view after Apply and no longer leaves the window deaf to
  the mouse and keys, and the picture no longer comes up stretched with Keep Aspect Ratio.
  *(reported by Alf)*

- **The +3**: 720K disks load again, and a tape loads even with a disk in drive A.

- **HALT on the last byte of contended memory** runs its idle cycles at the next byte, as a
  real Z80 does; HALT2INT (Mark Woodmass) passes on the 48K, 128K and +2.

- **The PC keyboard on ZX Evo** no longer repeats keys by itself.

- **`.`, `,`, Delete and the arrows in programs that read the keyboard themselves**, such as
  NEXTplorer. These PC keys press two Spectrum keys (`.` is Symbol Shift+M, Delete is Caps
  Shift+0); the shift now goes down first and up last, so such a program no longer sees the
  key without it.

- **Changed disks and tapes are asked about** on exit, eject and replace, a format that
  cannot be written asks where to save, and a save that fails says so.

- **A broken or cut file** - a disk, a tape or a snapshot - is refused instead of crashing or
  hanging the emulator.

- **A TR-DOS program copied to tape** keeps its variables and its autostart line.

- **Quitting while an RZX records** keeps the whole recording.

- **A machine switch, a reset or another file during fast loading** no longer freezes the
  window or brings the old machine back.

- **A folder of thousands of files** no longer freezes the window at start.

- **The command line** warns about an unknown option, reads `#`, `$` and `0x` as hex, and
  started from a console no longer quits at once.

- **Shift or Ctrl with a hotkey** of no combination of its own does what the key alone does
  and stays pressed for the machine: Ctrl+F12 on TSConf opens the TS-BIOS setup.

- **Gamepads**: a `.pad` file with a non-Latin name loads on Windows, and the question about
  a game's bindings can be cancelled.

- **Smaller things**: the palette editor holds its changes until Apply, screenshots go where
  they say, Apply with another model keeps the other pages, Open in the Disk Manager no
  longer starts the disk, the docked virtual keyboard follows the window's width at once,
  Record works on an empty deck, and many messages and tooltips are corrected.

## 2026.7 - 2026-10-10

### Added

- **A menu bar, a toolbar and a status bar**:
  - The menus carry every command with its hotkey, a command with its icon and a setting with
    its tick. File keeps the last ten images opened. *(thanks to Volutar)*
  - The toolbar holds the buttons you choose: right-click it to add or remove one, drag one to
    move it. It starts with the everyday commands, Mute and the time controls.
  - The status bar shows the machine, the clock, the frame rate, the tape and each drive; a
    click opens its window, a right-click its menu. A Kempston joystick and mouse light up
    there while a program reads them.
  - In fullscreen they come up when the pointer rests at the top of the screen. With Low
    latency on, the screen flashes as a menu opens there. *(thanks to Volutar)*

- **Mute** on the toolbar silences the speakers, while recordings keep the sound. The volume is
  beside it, and Alt+wheel over the picture sets it - the bare wheel no longer does.
  *(thanks to Volutar)*

- **Quick save and quick load** on F5 and F9, and Shift+F9 takes a quick load back. The save
  outlives the session, on every machine. *(thanks to Volutar)*

- **SZX snapshots**, now the default format for Save and quick save.
  - A 48K, 128K, +2, +2A, +3, Pentagon or Scorpion snapshot opens in other emulators that read
    the format, and theirs open here.
  - One saved here puts the machine back exactly: the sound chips, the beam to the dot, a disk
    command or a tape block halfway through.
  - ZX Evolution, TSConf, ATM, Profi, Phoenix and ALF save as SZX too, which only Xpeccy+ opens.
  - A snapshot opens on the machine it was taken on. What it was taken with and this machine
    lacks - other ULA timings, ULA+, a Beta 128 - is named in a warning.
  - The tape and the disks are linked by name, not carried in the file. What Xpeccy+ keeps in
    the format is written up in `docs/szx-format.md`.

- **The RZX player shows what is in a recording** - what made it, the machine, its length, its
  snapshots and blocks - and goes to any point: a click on the bar, a double click on a block.
  Fast forward, slow motion and rewind work while it plays.

- **RZX recording** on Shift+F6, in the new Capture menu with the screenshots, video and sound.
  - The file goes beside the image in use and is named after it; Play in the RZX player plays
    it as soon as it is stopped.
  - Rewind and slow motion work while recording, and the file says how much they were used. A
    reset, a snapshot loaded, a POKE or an edit in the debugger is joined on.
  - Record while a recording plays goes on in that file from that point, and Open and Continue
    from the end of a file. Bookmarks mark where to roll back to.
  - The RZX player has a bookmark button and lists the recording as it is made.
    *(thanks to Volutar)*

- **Input overlay** (View, Input Overlay, experimental): the ZX keyboard, a Kempston joystick
  and mouse drawn over the picture, lit as they are used - for streams and videos. In an RZX
  replay it shows what the player pressed.

- **Hotkey layouts**: Modern, the new default, and Classic, the keys as they were. Keys you
  change are kept as Custom over either, and an older config keeps them too.
  - Modern leaves the machine every key it has: Esc is BREAK, F10 opens the debugger,
    Shift+F10 is NMI, Shift+F4 takes the tape to its start, and the Alt+arrows rewind, run
    fast, slow down and run flat out.
  - Fast forward, slow motion and Fast mode switch on a tap and last while a key is held;
    Options, Emulation, has the old toggle and hold too.
  - Ctrl+Alt (Ctrl+Cmd on a Mac) lets the mouse and the keyboard go, and a click on the
    picture takes the mouse only while a program reads it.
  - The Hotkeys page holds the debugger's keys too, searches by action or by key, says when a
    key is taken, and gives each action a second key. *(thanks to Volutar for the search)*
  - Hotkeys work in any keyboard layout and from the tool windows, and their Shift or Ctrl no
    longer holds Caps or Symbol Shift down on the machine. *(thanks to Volutar)*

- **Labels as you type in the debugger**: label names are offered in the listing, the dump, the
  watcher and breakpoint conditions, and the listing assembles labels in operands, label+2
  included. *(thanks to Volutar for the idea)*

- **An image's labels come with it**: a `.labels` file named after a snapshot, tape or disk
  loads into the debugger when it is opened, until the next image (Options, Debugger).

- **Rewind shows how far back it has gone**, in seconds under its sign; signs and messages on
  the picture fade out when they are over (Options, Appearance). *(thanks to Volutar)*

- **Run, mount or ask** for an opened tape or disk (Options, File types). Ask, the default, asks
  once and can remember; Shift held in the open dialog asks for that one file, as on a drop.

- **The machine a start takes**: the last one you picked, a fixed one, or ask each time
  (Options, Application). A machine an opened file switched to is for that file only: the
  next file your own machine can run goes back to it, and the next start takes yours too. The
  first start asks.

- **A Gamepads window**, from the toolbar, the new Input menu or Options, Input: for each player
  a device and the joystick it stands for - Kempston, either Sinclair port, Cursor/Protek/AGF,
  QAOP or keys of your own. A pad plays at once. *(thanks to Volutar for the design)*
  - A row of its table presses the joystick, any Spectrum key, a Kempston button, the Kempston
    mouse or an emulator action, with turbo; its button is pressed on the pad or picked.
  - The PC keyboard can be a player too, on the arrows or on WASD.
  - Bindings save to a `.pad` file, and one named after an image comes with it for player 1
    until the next image. An older `.pad` or config is brought across.
  - The Input menu switches the first player's joystick mid-game.
  - Picking Kempston switches it on for the machine, a new pad takes a free player and opens
    the window, and a pad coming or going says so on the screen.

### Changed

- **Options** is one list of pages down the left side, with Appearance and File types of their
  own and the hotkeys in sections, as in the menus. *(thanks to Volutar for the idea)*

- **Reload file** opens the last file again the way it was opened: any snapshot, tape, disk or
  RZX, started or not. Labels are read again only when you loaded them yourself.

- **Menus no longer pause the machine.** It can pause instead while another application has the
  focus (Options, Application).

- **The numpad no longer plays the Kempston** in the stock keyboard layouts: the keyboard as a
  player in the Gamepads window does it, on whichever keys you like.

- **Two floppy drives** unless a machine says otherwise, and Fast Disk Access in the disk
  manager too.

- **Advanced settings for a machine** is the gear beside the model.

- **Names**: menus and window titles in Title Case, hotkeys named as in the menus, styles
  without `.qss`, and Run ahead no longer marked experimental.

- **A new configuration** starts the sound devices at 80% each, so the AY is no longer buried
  under the beeper, and leaves the keyboard and HALT indicators off.

- **About** names the maintainer and the license, and no longer stops the machine.
  *(thanks to Volutar)*

- **A dot's screen and attribute address** is on Alt+click (Option+click on a Mac) instead of
  Ctrl+click.

### Fixed

- **RZX playback** keeps in step with the recording to its end, plays files with an SZX snapshot
  inside or beside them, opens from the menu on the first try - from the player too, on the
  machine it was made on - and ends cleanly when another file is opened. *(thanks to Volutar)*

- **The open dialog** no longer offers the file just saved under another extension. *(thanks to
  Volutar)*

- **The AY** answers to registers 0-15 only and reads back its port pins, as the chip does: a
  TurboSound FM tune on a plain AY no longer plays its FM part, and a 128K looks for its keypad.

- **`.sna` and `.z80` snapshots** keep interrupts as saved, in an NMI handler too, and a +2A or
  +3 one taken in 48 BASIC loads with its ROM.

- **Tool windows** - the tape and RZX players, the disk manager - open over the middle of the
  main window. A taller tape player gives the room to its block list.

- **Rewind at end** works for a program that loads its own parts, such as levels: a tape that
  has run out goes back to the start when the program asks for a block that is on it.

- **Flash loading** no longer resets the machine at the end of a load whose loader finds a
  block's lead-in itself, such as Jasper's.

- **Starting a tape** with no BASIC loader on it, only code, loads it with LOAD ""CODE
  instead of searching the tape forever. ZX Evolution and TSConf still cannot start one.

- **Debugger**: a click on the palette shows the color clicked, an instruction's bytes are
  edited without blanks padding the field, a label from the list goes into a watcher once, and
  the CMOS and disk panels show only on machines that have them. *(thanks to Volutar for the
  report)*

- **Antiflicker** no longer flickers while a window is being dragged, and its adaptive modes
  leave alone a game that scrolls slower than the frame rate, such as Robocop.
  *(thanks to Volutar for the report)*

- **A click on a title bar** no longer holds the picture for half a second on Windows.
  *(thanks to Volutar for the report)*

- **The virtual keyboard**, docked, shows over the picture in fullscreen with Low latency on; it
  took clicks without being seen. After a resize the pointer over it is no longer left as the
  sizing arrow. *(thanks to Volutar for the report)*

- **A folder as an SD card or a hard disk** always has the files in its root, takes ten times
  as many files, mounts fast and says what does not fit. *(thanks to nodeus for the report)*

- **Large disk images**: SD cards over 1 GB work, and on Windows hard disks over 2 GB too.
  *(thanks to nodeus for the report)*

- **Interface styles**: links take a color of the style's own, the selected tab stands out, and
  a checked menu item with an icon is framed. *(thanks to Volutar for the report)*

- **MIC is heard with the beeper** on the 48K, 128K and +2, a tenth as loud as EAR: speech in
  Cobra's Arc and the second voice in Dizzy are back.

- **128K and +2 paging**: port #3FFD pages memory like #7FFD, as on the real machines, so
  software that tells a 128K from a +3 that way no longer takes it for a +3.

- **Apply in Options** no longer moves the paused machine on by a frame or two.

- **The drive menus** no longer take a little more memory every time a menu opens.

## 2026.6.2 - 2026-10-03

### Fixed

- +2A/+3: once 48 BASIC has locked the memory paging, port 1FFD is locked as well and can no
  longer switch the ROM or turn on the all-RAM mode.
- Z80: SCF and CCF after a DD or FD prefix set flag bits 3 and 5 as a real CPU does - found by
  Tony Brewer.
- Kempston joystick: port 31 reads 0 with the stick at rest, as the interface's manual says, and
  on the 48K it answers whatever the upper byte of the port address is.
- +2, and any machine set to late timings: ULA snow is back. The +2 now snows as a real one does
  in Mark Woodmass's IR Contention 128.

## 2026.6.1 - 2026-10-03

### Fixed

- **The 48K, 128K, +2, +2A and +3 behave as the real machines do.** Each point is checked against
  a test as run on the real machine, with results from the
  [ZX Spectrum tests wiki](https://github.com/redcode/ZXSpectrum/wiki): photos by Guesser, Ricardo
  Martínez Cantero, Víctor Iborra, Marta Sevillano Mancilla, Brendon Alford and Richard Chandler.
  - +2A/+3: memory waits come two ticks earlier and last a tick longer on each line - Patrik Rak's
    Timing Test on a real +3 and +2A. An unused port between screen reads returns the last screen
    byte - Hikaru's +2A/+3 Floating Bus Test on a real +2A.
  - 128K and +2: reading port 7FFD switches memory pages, as on the real board - Mark Woodmass's
    FloatFFD on a real 128K.
  - 128K and +2: a port in the #C000-#FFFF range waits like the memory there when a slow page is
    paged in. Patrik Rak measured it on a real 128K in 2007: "The IO behaves the same way as on
    48k, with the addition of contending also ports in #C000-#FFFF range in case a contended page
    is paged in" ([World of Spectrum](https://worldofspectrum.org/forums/discussion/comment/215386/#Comment_215386)).
  - The +2 runs with late ULA timings, as every +2 tested does, and the 128K keeps early ones -
    Richard and Tim Butler's 128K timing tests on three 128Ks and three +2s, and Rak's test and
    Woodmass's OUTI Time on a +2.
  - 48K: the EAR bit still reads 1 for a short while after a program turns it off - Weiv's
    FE-Delay on a real issue 2 and issue 6A 48K.
  - A machine switched on starts at a random point of its frame, and a reset leaves it where it
    was - Peter Helcmanovsky's Time to First INT on a real 48K.

## 2026.6 - 2026-10-02

### Added

- **Video recording**: Ctrl+F7 writes the picture and the sound to an MP4 or MKV file through
  FFmpeg, in a form any player opens. The settings are on Options -> Video.
  - The bare picture scaled by whole pixels, or the window as shown, shader included.
  - The machine's own frame rate or 50 fps, a folder and a file name template.
  - H.264, H.265 and AV1, on the graphics card too (NVIDIA, AMD, Intel), or FFmpeg's own
    options typed in.
  - It can start and stop by itself - at the program's first code, at a reset, or when the PC
    reaches an address - and the command line has switches for all of it.
  - Without FFmpeg, the record key offers to get it: downloaded on Windows, installed by the
    package manager on Linux and by Homebrew on macOS.

- **Rewind**: hold Delete to go back through the last 30 seconds of play, picture and sound,
  and carry on from any point. The step and the length are on Xpeccy+ -> Emulation.

- **Slow motion and fast forward keys**: End and Home run the machine at 1/4 and x4 of its
  speed, sound included, as a toggle or while held. The speeds and the key behavior are on
  Xpeccy+ -> Emulation; loading a tape, disk or snapshot goes back to normal speed.

- **A VCR-style sign in the corner of the screen** while the machine is paused, or while
  rewind, fast mode, fast forward or slow motion is on.

- **Gamepad buttons press hotkeys**: a key bound to the pad acts as that key on the host
  keyboard, so it can rewind, or pause the machine and start it again.

- **Scorpion ZS 256 Turbo+** as a machine of its own, beside the yellow-board Scorpion ZS 256:
  a longer frame of 316 lines, the 7 MHz turbo with the waits the board puts on memory and
  ports, ProfROM 4.01 and SMUC. Both machines are built from the boards' schematics
  *(redrawn by romychs)*.

- **Profi v3 and Profi v5** instead of one Profi that was a mix of both. Each starts in its
  own factory BIOS: JV "Kramis" V.02 on v3, Micco ROM Bios 2.0 on v5 (1.0 is bundled too).
  - v3: 256K to 1M, including the 768K a board with three rows of chips had; 512x240 in the
    border's two colors, as the board draws it.
  - v5: the palette, the clock and the hard disk, on the ports the v5 controller gives them.
  - The 7 MHz turbo takes the waits the board puts on RAM, and goes off while the disk
    drive's head is loaded *(thanks to Volutar for the measurements and the schematic)*.
  - Fixed on both: paper brightness in 512x240, the Covox (on the parallel port, in stereo),
    writes to `#DFFD` reaching the sound chip, and the disk ports under CP/M.

### Changed

- **Adaptive antiflicker leaves moving pictures alone and follows scrolling GigaScreen.**
  Antiflicker is still off out of the box (Intensity 0); once switched on, it now starts in
  the adaptive 2-/3-frame mode, with Look ahead on: it catches a flicker sooner by running
  the next frames in advance.

- **Clearer gamepad binding window**: the pad's buttons have plain names ("Right trigger",
  "D-pad up"), and the choice follows the field you click into.

- **Tidier Options**: controllers and chips are named by their part numbers - Beta Disk
  (WD1793), NemoIDE, YM2149 - the settings groups have icons, and the check boxes of the
  Video page stand in one column. The Drives menu shows a folder icon for a folder.

### Fixed

- **Snapshots no longer crash soon after loading.** A `.z80` comes back exactly where it was
  saved; a `.sna` keeps no place in the frame, so F2 saves one at the frame's interrupt. The
  save dialog suggests `.z80`.

- **Bundled styles**: the Options tabs sit on a base line, radio buttons keep their place when
  checked, and separator lines are no longer near-black in the dark styles.

- **A held hotkey no longer repeats**, so fast mode, pause and the like stay switched instead of
  flickering; only the speed steps repeat.

- **Switching machines ends slow motion** set on the speed slider; it used to carry on
  unseen.

- **No crash when switching to TurboSound FM** in the options while a machine runs.

- **Disk access and waiting for a key no longer start the tape**, with its sound and the fast
  loading sign.

- **Clock chip**: the ZX Evo start menu shows its clock, every cell of the chip's memory keeps
  to itself, the day of the week counts from 1 and the alarm registers read back - on ZX Evo,
  Pentagon 1024, Profi and SMUC. ZX Evo settings saved earlier are carried over.

- **TSConf, ZX Evo and ATM Turbo show their own screen modes whole** whatever the border size;
  on TSConf the border setting is locked.

- **TSConf follows its FPGA sources more closely:**
  - interrupts, DMA, 1024K paging and SPG files work as on the board, and RAM mapped at #0000
    keeps its write protection;
  - sprites, tiles, the border and the palette are drawn as the board draws them, changes in
    mid-frame and text mode included;
  - at 14 MHz the processor waits for memory its cache does not hold, and DMA takes time;
  - disks run from the SD card as virtual drives, and TR-DOS can page memory and play sound.

- **ZX Evo (BaseConf) follows its FPGA sources more closely:**
  - Pentagon 16-color mode, hardware multicolor and the ATM screen modes show as they should;
  - keys read through the PS/2 port, the Magic Service, a reset and the frame interrupt
    behave as on the board, and a reset no longer says "SD card lost";
  - the ports, the palette, memory write protection, the clock and the disk ports in TR-DOS
    answer as the board decodes them, and Covox plays in TR-DOS too;
  - 14 MHz is no longer a flat 14: with the waits the board puts on memory, the sound chip and
    the disk controller, it is about 11 MHz on typical code.

- **Scorpion ZS 256 follows its board:**
  - the maker's own ROM 2.95, and the ports, the frame interrupt and the instruction timing
    of the yellow board;
  - the Magic button opens the service monitor from 128 BASIC and TR-DOS from 48 BASIC;
  - the Kempston port reads 0 with no joystick instead of #FF.

- **SMUC works with ProfROM**: its clock keeps time, its NVRAM keeps all 2K of settings, and
  the Kempston mouse works in the ProfROM monitor.

- **Hard disk images and SD cards**: the whole of a large image is reachable and the disk
  reports its real size, so NedoOS installs on it and boots from it; a new disk supports LBA,
  the NemoIDE alternate status port works, and a sector written to an SD card is no longer
  shifted by a byte. A folder with NedoOS in it, served as a hard disk, boots on ZX Evo too.

## 2026.5.1 - 2026-09-26

### Added

- **Arrow buttons on the debugger's stack panel** step it a word at a time.

### Changed

- **Faster tape loading.** Fast loading takes about half the time and shows the loading
  screen as it comes in, and Flash loading also works for games that carry their own copy
  of the ROM loader.

- **Better TZX support**: every block type is played, and tapes that lost blocks or reset
  after loading now start.

- **Reliable tape automatics**: auto play and stop follow the loader, known or not, and the
  tape stops once the game has taken over.

- **Faster emulation** in fast mode, about 15% on a Pentagon.

- **No Kempston joystick on the stock 48K, 128K and +2**, as they came. Switch it on in the
  machine's settings for a game that wants one.

### Fixed

- **More accurate 48K and 128K timings**: Richard Butler's timing tests pass in full, the
  128K with late timings.

- **The PSG clock follows the chip type** when switching between AY, TurboSound and
  TurboSound FM.

- **SAA1099 is back** among the machine's Sound devices, lost from Setup in 2026.5.

- **A `.z80` snapshot loads onto a reset machine**, as a `.sna` does.

## 2026.5 - 2026-09-23

### Added

- **Fast loading runs a tape through in seconds, whatever its loader.** One switch in the
  tape player: while a loader reads the tape the machine runs flat out and silent, the
  loading screen is shown as it comes in, and the game starts at normal speed from its first
  frame - R-Type takes about four seconds. Under it in Options, both on: **Flash loading**
  hands ROM blocks straight to the machine (what Fast loading used to mean), and **Edge
  detection** skips the wait for each pulse in the common loaders - switch that one off if a
  game does not load.

- **Disk manager** in the right-click menu, with Open, New, Save, Eject and Write protect for
  each drive. Clicked, it opens a window that lists a TR-DOS disk under its title, keeps up
  with what is written to it, and copies files to the tape or out as Hobeta or raw. A changed
  disk or tape is marked with a star. *(thanks to Volutar)*

- **The debugger's sound panel, rebuilt.** One tab per chip - PSG1, FM1, PSG2, FM2 - built from
  the machine in front of you, and it moves into a window of its own with the button, the menu
  or Alt+A.
  - The PSG page has all sixteen registers and a row per channel: the period, the mixer, the
    envelope drawn as its shape, and how loud the channel is as a meter.
  - The FM page has the timers and the channel 3 mode, a tab per channel, a row per operator
    with every parameter the chip has, and a star on the operators that reach the output.
  - Every number can be typed over, and a PSG channel can be silenced on its own.
  - Under both pages is an oscillogram of the sound, fine enough to count the edges of a beeper
    routine while you step. *(thanks to Volutar for the design)*

- **ALF TV Game**, the Belarusian ZX Spectrum console, in the stock 64K shape and with the
  128K expansion. Its ROM is bundled, so it boots into the games menu, and a cartridge opens
  as a cartridge image. It has no keyboard, so the keys drive its two joysticks: arrows with
  Space or Enter for player one, WASD with left Shift or left Ctrl for player two.
  *(thanks to Prusak, whose [zxbyte.ru](https://zxbyte.ru/alf.htm) has the schematic and the
  ROM dumps)*

- **Closer to the real machines.**
  - The floating bus, the Sinclair way on the 48K, 128K and +2 and the Amstrad way on the +2A
    and +3, which is what games that follow the beam - Cobra, Sidewize - need.
  - The ULA snow effect on the 48K and 128K: the rubbish on screen when the interrupt vector
    points at a screen bank, with a second switch for the machines whose RAM hangs under it.
  - Pentagon starts with the memory pattern a real one comes up with, specks and all.

- **Snapshots can be saved as `.z80`**, not only `.sna` - give the name a `.z80` ending in the
  save dialog. It is packed, so it comes out three to five times smaller; a machine the format
  has no name for says so rather than write something wrong.

- **The tape can be saved as a WAV recording**, to play back into a real machine - the
  button beside Save in the tape player. The dialog sets the rate, the sample size, the level
  and the silence at either end. Recordings written by earlier versions were mistimed, too
  quiet and cut off at the end; re-export anything that would not load.

- **A breakpoint can write down what it caught.** Tick Log in the breakpoint editor and every
  hit leaves a line in the event log - where it fired, the access and its byte, the registers
  and the pages in - alongside whatever else the breakpoint does. The log itself has to be on
  (Xpeccy+ -> General).

- **Alt+T switches the turbo the machine really has** - 7 MHz on a ZS Scorpion, ATM Turbo 2+,
  Pentagon 1024SL, Profi and ZXM-Phoenix, 7 and 14 MHz on ZX Evolution and TSConf, and Turbo
  mode in the right-click menu picks a step directly. The clock it lands on is shown bottom
  right for as long as it is not the machine's own, and the machine switching its turbo by
  itself says so too.

- **Reset to 48K, 128K, DOS and Service** as hotkeys, unbound until you give them keys -
  Reset to DOS included, which loses Alt+F12. The Reset menu names the starts the machine
  really has instead of ROM page numbers.

- **Two filters on the Sound page**, both on by default. High cut (anti-alias) takes off what
  is too high to be played back instead of folding it into what you hear, for about 1.5% of a
  processor core; Low cut (DC) takes each device's offset off before the mixer, so one of them
  drifting - a General Sound does - no longer eats the headroom they share. *(thanks to
  Volutar)*

- **`--wav-out FILE`** records the sound to a WAV file from startup, the same recording the
  hotkey makes.

### Changed

- **The machine's devices are on the Machine page of Options.** Storage, Input, Sound and
  Board, one row per device with its choice and a window for the rest. The ROM set is one
  button there, and the ROM a reset starts from is picked on its slot. The images moved to the
  right-click menu, so the Media tab keeps only what happens to the files you open.
  - A Beta Disk can have fewer than four drives, and a drive left out is not there at all.
  - The Kempston joystick can be left out; the +2A and +3 come without it, as they shipped.
  - TurboSound FM is a choice of its own, and the chip clock defaults to Auto: half the
    processor clock for an AY, 3.5 MHz for TurboSound FM.
  - A controller built into a board cannot be swapped out.

- **One slider for the machine's speed**, on the Machine page, with Alt+Plus and Alt+Minus on
  the keypad. Left of x1 picture and sound slow down together; right of it the CPU runs up to
  eight times faster at the same frame rate, the way an overclocked machine does. It always
  starts at x1, and the base clock has moved to Advanced settings. Past 14 MHz, software that
  times itself against the picture may not keep up.

- **The emulation is up to three times faster**, with nothing it emulates done differently -
  every frame, sample and byte of memory comes out as before. Fast forward reaches about x18 on
  the 48K and 128K, x29 on a Pentagon, x30 on ZX Evolution and x6 on TSConf, up from about x10
  and x4, and playing at normal speed takes a third less of the processor.

- **The tape player is the whole tape now.**
  - The transport buttons are laid out like a tape deck's - record, play, rewind, stop,
    eject - and the image it holds is named across the top with Open and Save beside it.
  - Auto play / stop, Fast loading and Rewind at end are on the player. Rewind at end starts
    off, and winds the tape back for the next load as well as for the Play button.
  - A block can be moved, dropped or copied to a disk straight from the list.
  - A reset stops the tape, and switching the machine also winds it back to the start.

- **The debugger's screen panel picks a screen with one click.** Main, shadow, both at once, or
  Auto following the machine; the bank and offset are behind a Custom button.
  - The picture is drawn in the machine's own colors, so a loaded palette, grayscale and ULA+
    all look like the real screen, and the flash attribute blinks.
  - Each picture is headed with the page it came from, and the heading lights up when that is
    the screen the machine is showing.
  - Moving over a dot says where it is and what holds it; a click holds the readout on one dot,
    an address typed in marks where it lands, and the right button copies one.
  - It moves into a window of its own with the button or Alt+S, which stays open after the
    debugger is closed and comes back at the size and in the place you left it.

- **TurboSound FM sounds like the chip it emulates.** The FM half of the YM2203 runs on the ymfm
  core, at the level it has against the AY on a real board, and a track that speaks through the
  chip's CSM mode says its words.

- **The right-click menu is shorter.** Watcher, Screen and Sound chips sit under Debugger,
  Machine, Turbo mode and Reset stand together, and clicking Debugger, Favorites or Reset
  itself does the obvious thing.

- **Advanced settings for a machine is tidier**: the pickers together at the top, the switches
  in one run under them, and Even M1 and the DD palette in a group of their own. The contention
  patterns are named after the chips that have them, Ferranti and Amstrad.

- **The colors a machine starts with are the Xpeccy+ palette** - the one that shipped as a
  preset file, built in now and named `Xpeccy+` in the palette list where it said `default`.

### Removed

- **The machines that are not ZX Spectrum** - MSX, Game Boy, NES, Commodore 64, BK0010, IBM PC,
  PC-9801 and Specialist. The settings lose the CPU type, cartridge mapper and mouse type rows.

- **Octal in the debugger**, which only the BK ever used. Addresses read as four hex digits
  everywhere, and X in a number field switches between hex and decimal.

### Fixed

- **More tapes load.** Loaders that time the tape themselves - ATF, Deflektor, Technician Ted -
  load now, and so do high-speed DeciLoad tapes, on a Profi as well. A tape that starts itself
  no longer eats the pilot tone of the next block, and Auto play starts the tape for a loader
  that does not count its edges in B, such as Styx's. *(thanks to Volutar for the last two)*

- **The tape player does what it shows.** Stop stops the tape until you press play, rewind it
  or put another one in, and Auto play / stop also stops it after a game's own loader. A
  double-clicked block is the one that loads, a tape opened while another plays starts from
  its beginning, the block mark and the progress bar keep up, and the record button records.

- **A WAV is read as the tape it is a recording of**, in under a second. Standard blocks come
  back as their bytes, named in the tape map and ready to save as `.tap`; a turbo loader is
  kept as the signal. Any sample size, float and stereo included, and opening one replaces the
  tape rather than adding to it.

- **A tape block named in BASIC tokens or graphics** showed an empty name in the block list.
  The tokens are spelled out and the graphics drawn now.

- **Sound.** Every AY and YM played a fraction of a semitone sharp. The beeper gets half the
  room the sound chips have instead of a quarter, and is let go on a reset or a snapshot. A
  pause between tape blocks is silent instead of holding a level, and so is a machine with no
  tape. *(thanks to Volutar for the last two)*

- **Z80 details.** `SCF` and `CCF` set the two undocumented flag bits the way a Zilog Z80 does,
  `BIT n,r` and `CPI` no longer leave a wrong value in them, and `RETI` puts the interrupt
  state back the way `RETN` does.

- **`IN #FE` bit 6** reads back the machine's own last `OUT #FE`, which is how a program tells
  an issue 2 board from an issue 3 one. Which board a machine is is a setting on the Machine
  page, and the +2A/+3 feed nothing back at all, as they really do.

- **Snapshots and recordings come back whole.** A saved `.sna` no longer loses BC', DE', HL' or
  the top bit of R, nor overwrites two bytes of a 48K's stack. A `.z80` saved mid-frame starts
  with the beam where it was, and one carrying a ROM page keeps every page after it. On ZX
  Evolution and ATM Turbo 2+ a snapshot runs instead of landing in the boot menu. RZX
  recordings play again, on Windows too, and a saved `.wav` has the right length in its header.

- **ZX Evolution** hears a TurboSound FM player on every AY port its firmware decodes, and no
  longer switches its own clock between 3.5 and 7 MHz. It and TSConf keep their NVRAM settings
  across starts now - whatever was saved before is gone, so set it once more.

- **ATM Turbo 2+ starts disks and tapes itself.** Opening a disk on it no longer switches the
  machine to a Pentagon.

- **A program that drives the SD card itself got nowhere.** The card answered as if it were past
  its idle state, and a single-block read following a multi-block one never stopped. A card
  image and a folder served as one are both affected. *(thanks to Alexander Nihirash for the
  card contents and the test tool)*

- **What you change on a machine stays with it** across a switch to another machine and back,
  and an update can still fix the machine itself. "Restore machine" throws it away, and a
  machine carrying your settings is marked with a `*`. Saving a machine always makes one of
  your own, under a name nothing else wears.

- **Resets and drives.** F12 and Alt+F12 sometimes did not take until a second press. Reset to
  48K on a +2A or +3 landed in the 128K menu. Copying files off a disk with deleted files on it
  picked the wrong ones, and ejecting a changed disk ignored Cancel. A disk in drive B at start
  read as "No disk" the first time TR-DOS turned to it, and the drive light flickered green
  while writing. *(thanks to Volutar for the last two)*

- **A breakpoint on the interrupt no longer stops the machine dead.** Unless it was set to
  open the debugger, the machine stood on the same interrupt and never went on.

- **The mouse moves with the hand on every host.** It no longer shoots off in one direction in
  a virtual machine or over a remote desktop, nor jumps when it is grabbed, and a sensitivity
  setting means the same at every zoom.

- **Smaller interface fixes.** Applying the settings is quick again, and on Windows 10 the
  title bars take a new color at once. The right-click menu no longer picks an item by itself
  when the mouse moves while the button goes down. A window opened from the settings no longer
  lets the settings behind it close first.

## 2026.4.1 - 2026-09-12

### Added

- **The Magic button works on ZX Evo.** F10 opens the EVO Magic Service over the running program
  and goes back to it.

- **TR-DOS emulation.** A drive the firmware marks virtual is served the way a real BaseConf
  serves it. A drive with a disk in it is left alone, so an image you opened still boots.

- **ZX Evo starts with a pattern in its memory**, the way real hardware does.

- **Holding a key on ZX Evo repeats it**, as its own keyboard does.

### Changed

- **ZX Evo is one machine again.** The two entries split by firmware generation are gone, and
  the one that remains runs either. It ships with EVO Reset Service 0.61 FE and NEO-DOS 0.60.

- **Both ZX Evo machines start with the Kempston mouse**, its wheel and the five-button joystick
  switched on, and the machine now reports itself as Xpeccy+ rather than a 2012 FPGA build.

### Fixed

- **The SD card and the hard disks were lost whenever the machine was switched**, so booting
  from them failed while the settings still named the image.

- **The machines had lost settings the old profiles carried.** Every clone is back to its YM
  sound chip, its Covox, its mouse and Kempston buttons, and the hard disk interface it comes
  with - SMUC on a Scorpion, Nemo on a ZX Evo. ZX Evo has its two-chip TurboSound again.

- **The AY clock and the stereo channel order follow the machine again.** They had become one
  setting shared by every machine, so whichever was up last decided the clock for all of them -
  and a 128K runs its AY faster than a clone does.

- **ZX Evo's text mode was drawn in the wrong place** and showed nothing at all. The 320x200
  modes of the ATM family were off center on every machine that has them.

- **Applying settings wiped the text mode font.**

- **ZX Evo:** a number of hardware details the service ROM and NedoOS depend on - reading the
  palette, the font and the virtual drive mask back, entering and leaving TR-DOS, and page write
  protection.

- **An NMI** no longer leaves the Z80 stuck in HALT.

## 2026.4 - 2026-09-11

### Added

- **Opening a file can switch to the machine that runs it** - a `.spg` to the TSConf, a 128K
  snapshot off the 48K, a TR-DOS disk to a Pentagon, a `.dsk` to the +3. Options -> Media ->
  File types sets it per format: switch when needed, ask, keep the machine, or always use one. A
  tape or a disk that is only mounted leaves the machine alone, and any change of machine says
  so at the bottom of the window.

- **The window title names the tape, disk or snapshot in use** - a tape once it plays, a disk
  once the machine reads it. That image goes straight into Favorites from the menu or a hotkey,
  under its own name or one you type.

- **Run ahead, experimental**: the emulator works a frame or two ahead of the screen, so a key
  press lands about 20 ms sooner. Options -> Xpeccy+ -> Emulation, off by default. It doubles
  the emulation work, puts the picture slightly ahead of the sound, and stands aside while a
  tape, a disk or an RZX recording is running.

- **A log, for when a screenshot is not enough.** `--log`, or Options -> Xpeccy+ -> General, and
  every event lands in `logs/<date>/` beside the emulator, carrying the frame and T-state it
  happened on and the part of the emulator it came from. `--log-groups video:debug,sound:off`
  tunes those parts one by one.

- **Sound follows the sound card's own sample rate** instead of asking for a fixed one, which on
  Windows could be heard as a faint whistle in quiet moments. Rate is Auto by default; 44100 and
  48000 can still be picked by hand, and the old 11025 and 22050 are gone.

- **Sound latency looks after itself**: 30 ms to start with, up when the buffer runs thin, back
  down after a long clean spell. The slider still sets it by hand, anywhere from 10 to 150 ms -
  bluetooth headphones want a good deal more than wired ones. Untick Auto adjust to keep it
  where you put it.

- **The virtual keyboard**, on the menu and Alt+K, can be resized, and can sit under the
  emulator window at its width. Right-click an empty spot on it for those choices.

- **Reload snapshot and labels** works outside the debugger too, with a hotkey of its own - pick
  one in Options -> Xpeccy+ -> Keys.

### Changed

- **Profiles are gone: a machine is a machine again.** The emulator knows what a 48K, a 128K, a
  Pentagon or a Scorpion is, and what you change on one is kept for that one - so an update can
  fix a machine without touching your settings. Your old profiles come across on first start.
  - Options -> Machine holds what a machine *is*: its CPU, memory, ROMs and the ROM it resets
    into. ROM sets went with the profiles - a machine carries its ROMs, one row per slot, and
    another TR-DOS is another file rather than another set.
  - Machines of your own: set one up, Save machine, and it stands in the list beside the ones
    that ship.
  - The whole configuration is one text file you can export, import, or reset to what the
    emulator ships with.
  - Machines, screen layouts, palettes, shaders, styles and keymaps live inside the binary; a
    file of the same name in the config directory replaces one, so a shipped fix reaches
    everyone who has not touched it.
  - The names are the hardware's. The +2 is a machine of its own; the two Spectrums with a disk
    interface bolted on are not shipped any more - fit one yourself and keep it.
  - The 128K runs on a core of its own instead of the Pentagon's, and the screen layouts are
    named after the ULA they belong to: `ULA.48`, `ULA.128`, `ULA.Pentagon`.

- **Xpeccy+ is a ZX Spectrum emulator only now.** MSX, Game Boy, NES, Commodore 64, BK0010, IBM
  PC, PC-9801, Specialist and ALF are gone, and so is everything only they used - in the
  machine, CPU, disk and hard disk lists, and in the debugger.

- **The border is a choice of fixed sizes** - none (256x192), tiny (272x208), small (288x224),
  medium (320x240), full (352x288) and overscan - instead of a percentage. It starts on full,
  the whole PAL frame a TV of the day showed. Every machine shows the same size picture with the
  screen exactly in the middle, so switching machines no longer moves it around; overscan is the
  one that varies, showing every dot the machine puts out. Changing it now takes effect on
  Apply, window and all.

- **In a window the picture is always drawn at a whole number of pixels per dot** - some border
  sizes used to come out a pixel wider in a few columns at x3 and x5. Fullscreen fits the
  picture to the screen and fills the sides of a wide one with the machine's own border instead
  of black bars. The shader is skipped at size x1, where there is nothing for it to work on.

- **The tape player's block list says what is on the tape**: the name in bold, the size in
  bytes, and what a header announces - `PROGRAM LINE 10`, `CODE 32768,2786`. TZX images label
  their own blocks, so a game's levels are named too. The same list is the tape map in Options
  -> Media -> Tape, where the stop mark of a block takes a click again.

- **Gamepad buttons can be bound by name** - A, B, d-pad up, left stick - instead of by number,
  so one map fits pads of different makes. Maps written the old way still work, and a
  `gamecontrollerdb.txt` dropped in the config folder is picked up.

- **Options was rebuilt around the machine.** The Video page keeps what the picture is made of
  apart from how the window shows it; the interface style moved to Xpeccy+ -> General, the old
  Tools page is that General page now, Low latency and the indicators have a page of their own
  (Emulation), Storage is called Media, and most settings say what they do when the mouse rests
  on them.

- **Bookmarks are now Favorites**, and the list has a window of its own - Manage... at the
  bottom of the Favorites menu - instead of taking up room in Options.

- **Options -> Media -> Disk:** the interleave list shows the order the sectors go in on a
  track, TR-DOS's own (1, 9, 2, 10...) by default. Without fast disk access the drive head steps
  and settles as slowly as a real one.

- **Open... in the right-click menu** goes straight to the file dialog, for any kind of image,
  the way F3 does, instead of asking first whether it is a snapshot, a tape or a disk. The file
  dialogs no longer cut long file names short.

### Fixed

- **Disks with loaders of their own work again.** CHORDOUT no longer hangs when it goes back to
  the disk, Battle Command finishes loading without stuttering on the way, and the Profi's
  service ROM gets past its disk check.

- **The Profi's keyboard works again** - the cursor keys and the other PC keys no longer stick.
  With Grab keyboard on it takes the layout of the Profi's own PC keyboard, which is what the
  keyboard test in its service menu expects.

- **The sound no longer clicks.** On the machines it happened to, part of the sound was never
  made at all, so no latency setting could help - whether a machine was hit came down to how two
  threads happened to be scheduled, which is why it plagued some people and never showed up for
  others. The buffer also keeps a reserve now and holds it against the drift between the sound
  card's clock and the computer's.

- **A machine that turns its own turbo on** - Scorpion, ATM, ZX Evolution, or a `.spg` that asks
  for one - no longer leaves it on for the machine you switch to next. A `.spg` that asks for 14
  MHz now gets 14 MHz, not 10.5.

- **`.z80` snapshots from a +2, +2A or +3** load now, and a 48K `.z80` no longer drops to the
  128 menu on a Pentagon or any other 128K machine.

- **A tape stops at its end** when "Rewind at end" is off. It rewound whatever the setting said,
  so a tape the loader could make nothing of started itself over and over.

- **A gamepad keeps its setting** while it is unplugged or asleep, two pads of the same model no
  longer swap places, and a press reaches the machine right away instead of sitting for up to 40
  ms.

- **Picking a palette preset** changes the colors right away again on the 48K and 128K, where
  they only changed after a reset. The palette editor had the same problem.

- **Recording to WAV** writes the file at the rate and depth the emulator is really playing at -
  it always claimed 44100 Hz, 8 bit - and the grainy beat that used to ride on the recording is
  gone.

- **The emulator no longer crashes on some Intel graphics** a moment after the options dialog is
  closed.

- **Opening a tape or a disk** starts it whatever keyboard layout is picked.

- **Cancel in Options** really cancels a ROM picked on the Machine page, and Apply leaves a
  whole picture on screen instead of half of one frame over half of another.

- **Holding a key down on the virtual keyboard** with the right mouse button works again.

- **Smaller interface fixes**: sliders keep their tick marks under every interface style, the
  Video and Emulation pages line up in columns, the ROM/RAM boxes in the debugger's memory map
  are no longer stretched wide when it opens, and the smaller windows Options opens close with
  the same red cross as the dialog itself.

## 2026.3.2 - 2026-09-03

### Fixed

- **TSConf:** a `.spg` opened on a machine that has not booted yet is no longer a black screen.
  The palette now starts out as the standard 16 colors, the way a loader leaves it.

- **TSConf:** an effect that sets the border or a tile offset once per line no longer leaves a
  20-pixel strip of the previous line's color down the left edge. The line interrupt now arrives
  with the blanking, the way the hardware sends it.

- **TSConf:** the border starts out black instead of white, which is where the machine's own
  register leaves it. What color it ends up is the ROM's business - TR-DOS sets black, 128 BASIC
  white - and a snapshot loaded without either now looks the same as on hardware.

- **TSConf:** switching the line or DMA interrupt off now also drops one that is already
  waiting. The demo *cpir* fell apart and started over about twenty seconds in because of it.

- **The window now comes up before the machine starts running**, with a picture in it from the
  first moment, and takes about a third less time to get there. Most visible on macOS, where a
  file opened from Finder could be heard playing before anything was seen.

- **macOS:** Finder knows which files Xpeccy+ opens, so they are offered in "Open With".

## 2026.3.1 - 2026-09-02

### Fixed

- **TSConf:** programs that set the TS registers by writing into the FMAPS memory window instead
  of using `out` now run. Reported by Sergei Smirnov.

## 2026.3 - 2026-09-02

### Added

- **A tape or a disk opened in the emulator now starts by itself** - from the Open menu, a
  bookmark or a file dropped on the window, the same as one named on the command line. Turn it
  off with "Auto-run opened media" in Setup - Storage, or hold Shift while dropping a file to
  pick Run or Mount just for that one.

- **The register panel picks its shape from a menu on its header** (right click), and has a
  third one: a wide layout with four columns of registers and the flags standing beside them,
  which sits well above the disassembler. The panel fits itself to the chosen shape and hands
  the freed room to the panels under it, so nothing has to be dragged.

- **The memory heat map has a panel of its own** in the debugger. It draws the address space as
  its four 16K slots side by side, each headed with the range it covers, one square per four
  bytes; a single RAM/ROM page is drawn byte by byte instead. A cell takes the color of
  whatever the CPU did there most - read, written or executed - and gray when nothing did. All
  three counters can be shown at once or one at a time, and the legend under the picture doubles
  as the readout for the cell under the cursor. A double click jumps the disassembler there.
  Collecting, resetting and exporting moved here from the disassembler's options menu.

- **A folder on the host can stand in for an SD card or a hard disk image.** Pick a folder
  instead of an image file in Setup - Storage (or pass one to `--sdcard`) and it shows up in the
  emulator as a read-only FAT32 card or disk: drop files in from the desktop and they are there,
  no image to build or resize. Long and Russian names are kept.

- **`--sdcard FILE`** selects an SD-card image at startup. (nihirash)

- **A Nix flake**, for building and running on NixOS/Nix-based systems. (nihirash)

- **On Windows 11, window titlebars** now follow the chosen interface style instead of always
  looking like the plain system one.

- **The disassembler's jump-target arrow** now also shows up for unconditional `jp`/`call` and
  for `ret`, not just conditional jumps and calls.

### Changed

- **The Storage options and the tape player say what they do.** No more "Turbo" and "Autoplay":
  the checkboxes have real names, every icon button has hover text, and the speed slider is on
  both pages, reading out the per cent it is set to.

- **A tape played to its end starts over on Play** instead of doing nothing. "Rewind at end" on
  the Tape page turns that off.

- **The memory map panel is gone - its controls are in the MEMMAP block** of the side panel.
  Each of the four 16K banks is a ROM/RAM box and a page number to type in, and a bank set by
  hand stays highlighted until the machine pages over it. Restore is on the right-click menu of
  the block. Machines that do not page in 16K blocks keep the read-only list they had.

- **A register that changed lights only the byte that changed**, not the whole field - so `IR`
  shows that `I` moved even though `R` moves on nearly every instruction. `PC` and `SP` stay
  whole, nothing touches half of an address. "Split pairs" in the menu on the CPU panel's header
  turns it back into the whole-field highlight.

- **The stack panel fills its whole height** instead of always showing nine entries, and the
  offset it starts from is set in Setup - Xpeccy+ - Debugger. The entries are centered now, and
  the row at SP itself is highlighted and shows its own address instead of an offset.

- **The Leds page of Setup is now Indicators**, a row per indicator: the icon it draws on
  screen, its name and a line saying what it shows.

- **The bundled profiles were gone over machine by machine** and now match the real hardware
  more closely. Profiles you already have are left alone; update them by hand to pick this up.

- **The debugger headers that react to a mouse click** - CPU, MEMMAP, PORTS and FRAME - are
  marked with a dot in the corner.

### Fixed

- **Files dropped on the window open again when their path has spaces in it**, and a drop is
  never taken as a move, which could have the file manager delete the original. Dropping several
  files at once opens the first instead of loading them over each other, and a dropped `.rzx`
  now starts playing.

- **The checkboxes in the breakpoint list** follow the chosen interface style, sit centered
  under their headings, and no longer leave a stray outline on the empty half of a cell. Flags a
  breakpoint has no use for - the F/R/W of an IRQ or of a global condition - are left blank
  instead of quietly taking clicks.

- **Memory contention is accurate on the 48K, 128K, +2 and +2A/+3.** The ULA now also holds the
  CPU during an instruction's idle ticks and during `IN`, and the screen is read ahead of the
  beam the way the real one does. `LDIR` across the screen used to run about a fifth too fast;
  timing tests, beam-racing demos and multicolor now match a real machine.

- **The +2A/+3 raster and interrupt position** match the documented figures, and those machines
  no longer contend port access, which their ASIC does not do.

- **Pentagon, 128K, +2A/+3 and Scorpion** now hold the frame interrupt for the 36 T-states the
  real machines do, instead of the 48K's 32.

- **Scorpion ZS 256** draws its borders and retrace at the documented widths, and takes the
  frame interrupt where the real machine does.

- **The disassembler no longer loses its selected row's highlight** and syntax colors when the
  debugger loses focus.

- **Copying or saving the disassembly** now keeps the blank line between branches, matching the
  on-screen listing.

- **Half-register opcodes** now disassemble as `IXH`/`IXL`/`IYH`/`IYL` instead of
  `HX`/`LX`/`HY`/`LY` (the old names still work when typing code in).

- **Jumping to an address (F4) or returning (F5)** in the disassembler now puts the cursor in
  the right place instead of leaving it off by a row or back at the top. The blank lines between
  blocks count as rows too, so the jump and Page Up no longer step over lines.

- **Screenshots** no longer have transparent pixels, and ZX screenshots with the border kept are
  now centered correctly.

- **On macOS, the hotkey editor** now shows the correct modifier for the key you press (Ctrl no
  longer gets swapped with Cmd), and Options opens with the native Cmd+, by default.

- **On macOS, Cmd+Q** now quits the app (it used to do nothing). Alt+F4 already quit on Windows
  and Linux.

- **The debugger window** no longer takes noticeably longer to open the first time.

- **The icons on the debugger's panel tabs** are centered again when an interface style is in
  use, instead of sitting left of the middle.

- **Emulation timing** is more precise: it used to run every machine up to ~1% faster than real
  hardware, affecting audio pitch and frame rate.

- **The FPS indicator** now shows a more accurate frame rate, including right after unpausing.

- **Smaller interface fixes**: the toolbar icons read on dark styles, the debugger's context
  menus use the interface font, the breakpoint list keeps its column widths and no longer wastes
  room on the address column, the stack panel comes back its own size after a restart, and a
  constant in the listing goes bold instead of changing color under the cursor.

### From upstream

Taken from [Xpeccy](https://github.com/samstyle/Xpeccy) build `20260824`, by SAM style.

- **A new hardware profile, `PentEvo21`** ("Evo Baseconf, after 2021"), alongside the existing
  PentEvo. Marked unstable by upstream.

- **Jumping to an address in the disassembler (F4) or returning (F5)** no longer leaves a
  duplicate entry in the jump history.

## 2026.2 - 2026-08-21

### Added

- **The side panel of the debugger shows the frame number**, under SIGNALS: frames since reset,
  the same number breakpoint conditions read as `FRAME`. A right click on it puts the counter
  back to 0.

- **The ports in that panel are a list of your own now.** The ones a machine keeps by itself are
  in it from the start, any port on the bus can join them (up to 16 per profile), and each one
  can be switched off without leaving the list. The cell shows the last value that went through
  the port, either way. A port of four digits is the address as it is (`7FFD`, `BFFE` for one
  keyboard half-row); two digits are a byte port and only the low byte counts, which is what
  catches `in a,(31)` on the Kempston joystick or `out (#FE),a` on the border - the Z80 puts A
  in the high byte there. Edited in Options - Debugger, or by a right click on the PORTS block.

- **Blocks of that panel can be turned off** - ports, signals, frame, beam position - in
  Options - Debugger. That page is laid out anew: the style picker and the font moved into
  View, the panel switches and the port list sit under it, and the palette takes the whole
  height beside them.

- **Conditional breakpoints** (the way Unreal's debugger does it): a breakpoint can carry a
  C-like condition and only stops when it is true - `bc == 0x1234`, `(out & 0xff) == 0xfd`. A
  condition with no address of its own is a breakpoint in itself: it is checked after every
  instruction and stops while it is true, or only when it becomes true if "On change" is ticked.
  Expressions take CPU registers, labels, memory (`M(x)`, `[x]`), the last memory/IO access
  (`RD`, `WR`, `MDT`, `IN`, `OUT`, `VAL`), the machine state (`DOS`, `SLOT0`..`SLOT3`, `FRAME`,
  the beam position `RAYX`/`RAYY`, `RAY(x, y)` for the instruction the beam passed a given dot
  in) and the breakpoint's own hit counter (`HITS`), so an address breakpoint with `HITS > 30`
  lets the first 30 hits pass and stops on the 31st, and `FRAME == 300` stops on the first
  instruction of frame 300. Numbers follow the same rules as the assembler in the disassembler
  window - decimal, `0x`/`#` for hex, a leading zero for octal - and while a condition is typed,
  the line under the field shows how it was understood, with the priorities as brackets. The `?`
  button in the breakpoint editor lists them all with examples. Conditions are saved and loaded
  with the breakpoint list, and the list can be loaded at startup with `--brk FILE`, which also
  reads Unreal's `bpx.ini` format (`x0=0x80A6`, `r0=0x8000-0x8FFF`) - the one sjasmplus writes.

- **The disassembly listing reads more like a listing** (ideas borrowed from Spectaculator): the
  address and the opcode columns can be dimmed, constants are colored and labels go bold, and
  an empty line follows every `RET`/`JP`/`JR`. Four switches in the debugger Options menu, kept
  between runs; the constant color is `Const` in the palette editor and every bundled style
  brings its own.

- **Address jumps in the debugger from the keyboard** (the way Unreal's debugger does it): `G`
  puts the cursor on the address of the first row - in the disassembler and in the memory dump -
  ready for a new address. In the dump `Ctrl+P`, `Ctrl+S`, `Ctrl+B`, `Ctrl+D`, `Ctrl+H`,
  `Ctrl+X` and `Ctrl+Y` jump to what `PC`, `SP`, `BC`, `DE`, `HL`, `IX` and `IY` point at, the
  same as a right click on the register name. All of them are rebindable; `Ctrl+S` in the dump
  no longer opens "Save dump".

- **Autoload for tapes and disks given on the command line** (the way a snapshot always did).
  The loading method is the standard one for the machine and is picked automatically. To only
  mount the file, use `--no-autostart`.

### Changed

- **Watcher expressions** understand the same syntax as breakpoint conditions - comparisons,
  logic, shifts, `M(x)` and the last memory/IO access. Single Z80 registers (`b`, `c`, `h'`,
  `ixl` and the rest) can be used as well. **Two things changed meaning**: a number without a
  prefix is decimal now, where it used to be read in the machine's base, so hex needs `0x` or
  `#` (`hl == 4000` is four thousand, `hl == 0x4000` is the screen) and a name is never a
  number, which is what makes `bc` unambiguously the register pair; and operator priorities are
  C's now, so mixed bitwise and arithmetic can shift - `hl&0xff+1` used to mean `(hl&0xff)+1`
  and now means `hl&(0xff+1)`. Labels, `.name`, `[x]` and `0x` work as before, and nothing on
  disk holds expressions, so saved xmap/label files are not affected.

- **One set of AY/TurboSound settings instead of three.** Sound now asks how many chips there
  are - none, one, TurboSound (NedoPC) or TurboSound (ZX Next) - and the type, clock and stereo
  mode apply to all of them. No machine ever mixed different chips, clocks or stereo layouts in
  one TurboSound, so there is nothing left to set per chip. In the profile they are five `psg.*`
  keys instead of ten; a profile written by an older build is read as before and converted the
  first time it is saved.

- **The stereo separation is adjustable** (the mixing itself is Volutar's): a `Separation`
  slider runs from mono to full panorama, and profiles ship at 75%.

- **Profiles ship closer to the real machines**: the 48K has no sound chip at all, every other
  one has a single chip instead of TurboSound - an AY at 1.773447 MHz on 128/+2/+3, at 1.75 MHz
  on the clones. SounDrive is off, plain Covox stays on the clones. The Sinclair machines play
  the AY in mono, the way a television of the day took it; the clones keep the layout they were
  built with - ABC on Pentagon, ATM and Evo, ACB on Profi, BAC on Scorpion.

- **`I` and `R` are one `IR` field in the debugger**, and share a line with `IM` when the
  register panel is wide enough for two columns.

- **The debugger and the watcher go by their names now** - deBUGa and WUTcha are gone from the
  window titles, the menu, the hotkey list and the Options page. A handful of interface typos
  went with them (`Maping`, `Palete`, `Lenght`, `Ouput`, `MSX Maper`, `Debuger`).

### Fixed

- **A breakpoint loaded from a file** could come up with random flags - most visibly a stray
  "temporary" one - because the loader left part of the record uninitialized.

- **The context menu of a changed register is readable again.** It took the pink highlight of
  the field as its own background.

- **The register panel comes back the way it was left.** It was rebuilt in one column on every
  start, whatever the saved layout said, and pushed the panels under it down.

- **Two more visual artefacts in ZX Evo (TSConf) demos**: a seam running along the horizon, and
  single dots of a wrong color drifting about the picture. Both show in the greetings part of
  *Synchronization*.

- **Smaller interface fixes**: the `Sublime` style takes its chrome colors from Monokai Classic
  and keeps constants readable on the PC row, the hotkey list no longer cuts long names short,
  and a picked AY frequency is readable again in the sound settings.

### From upstream

Taken from [Xpeccy](https://github.com/samstyle/Xpeccy) builds `20260814` to `20260816`, by
SAM style.

- **A palette panel in the debugger**: all 256 colors at once, with the index and the RGB of
  the one you click.

## 2026.1 - 2026-08-14

Entries marked **(Volutar)** are the work of [Volutar](https://github.com/Volutar), taken from
[his fork](https://github.com/Volutar/Xpeccy) with his authorship kept on every commit.

### Added

- **Eight interface styles**, in `config/styles` - pick one in Setup - Xpeccy+ - Debugger -
  Style Sheet. `Light`, `Dark`, `ZX Spectrum`, and five from the editors people already use:
  `Sublime` (Monokai), `Gruvbox` (Pavel Pertsev), `Solarized Dark` and `Solarized Light` (Ethan
  Schoonover), `Dracula` (Zeno Rocha and contributors) - their palettes, under the same MIT
  license. Each style also brings the debugger colors a style sheet cannot reach, in a `.pal`
  file next to it; they stay editable in Setup - Xpeccy+ - Debugger - Palette.

- **DejaVu Sans Mono ships with the emulator** (Volutar), so the debugger lines up the same way
  everywhere - macOS has no copy of it at all. It keeps its own license, see `LICENSE_DEJAVU`.

- **Kempston joystick (port `#1F`) on ATM Turbo 2+, ZXM-Phoenix, ZX Spectrum +2 and +3.**
  (Volutar)

- **Disk images with more than 80 tracks**, in both `.trd` and `.scl`. (Volutar)

- **macOS builds again, and stays that way** - every change is built, started and packed into a
  DMG on an Apple silicon runner.

- **The debugger's panels can be arranged freely** (experimental). Registers, disassembler,
  memory map and stack are dock panels now, so any of them can be dragged, split, tabbed or put
  side by side, and the arrangement is remembered. Registers switch to two columns when the
  panel has room for them. `Reset panel layout` in the disassembler options puts everything
  back.

- **Bytes per row in the dumps** - `Auto`, `8`, `12` or `16`, next to the code page. `Auto`
  fills the width a group at a time. The track dump has it too, where a line was always eight
  bytes long.

### Changed

- **ZX Evo (TSConf) has a screen geometry of its own** instead of borrowing Pentagon's. Its
  border and blanking are where the real machine has them, which is what raster effects and the
  line interrupt are timed against.

- **The debugger opens at 960x720**, and its font and screen zoom start smaller, so the window
  fits a 1280x800 display.

- **Labels stand out in the disassembler.** They share the disk ID colors, so a style sets them
  and Setup - Xpeccy+ - Debugger - Palette retunes them.

- **The dumps read in groups of four.** Cells no longer stretch with the panel: they keep a
  fixed width, line up from the left and leave a gap every four bytes, the same in the memory,
  track and register dumps. A register dump row now says which pointer it follows, `HL (1234):`.

- **Small changes to the defaults**, mostly to get around conflicts found on macOS:
  - profiles no longer pick a keyboard layout. The one they carried was laid out for 48K
    machines only, so a 128K one was added next to it. Details in `config/keymaps/README.md`
  - border size is now 100% at scale 2 - not every configuration was shown correctly

- **More fits on the debugger's screen** (Volutar): tighter margins, spacing and row heights
  across 23 panels, nine stack entries where there were six. No panel moved.

- **The on-screen keyboard is drawn the classic skewed way**, with a key map to match. (Volutar)

- **Less separated AY stereo** (Volutar) - three sixteenths of each side channel bleed into the
  other. Volume unchanged, mono sounds exactly as before.

- **Windows: `Shift+Alt+Space` sets a read breakpoint** on the cell under the cursor (Volutar).
  Plain `Alt+Space` belongs to the system menu there, so that breakpoint had no key at all.
  Other platforms are unchanged.

### Fixed

- **An update brought no new files to an existing installation** on macOS and Linux. The shipped
  configuration was copied only into an empty config directory, so styles, ROMs or palettes
  added by a later version showed up only after deleting the old one. Whatever is missing is
  filled in on every start now; files already there, edited or not, are left alone. Windows runs
  from that directory and was never affected.

- **ZX Evo (TSConf): a number of problems with keeping up with the ray**, in every screen mode.
  Programs that drive the picture from the raster - most demos - lost or shifted lines, showed
  strips of rubbish next to moving objects, and rippled over screens that should have been
  still.

- **macOS drew a black screen** - it has no OpenGL compatibility profile above 2.1, so every
  shader failed to compile while everything else carried on working. It asks for a 3.3 core
  profile there now.

- **A style sheet took the debugger's font away**, dropping the disassembler and the dumps to
  the interface font, proportional and a size smaller.

- **Labels in the disassembler were drawn in the interface font** as well, for the same reason.

- **The track dump's field markers ignored the palette** - three pastels compiled into the
  panel, so a dark style hid the bytes. They are palette entries now, background and text.

- **The emulator crashed on its way out when the window had never been shown**, which is exactly
  what `--help` does.

- **The first frame bound a texture that had never been generated.**

- **ZXM-Phoenix paged the wrong memory** (Volutar): bits 4, 6 and 7 of port `#1FFD` were masked
  and shifted as one.

- **Profi did not initialize port `#DFFD` on reset.** (Volutar)

- **The debugger's disk dump stopped at 83 tracks**, a hardcoded number derived from nothing. It
  reads the drive's own geometry now.

- **Long profile names were cut off** in Setup - Xpeccy+ - Profiles, and the mark on the current
  profile pushed its name sideways.

### From upstream

Taken from [Xpeccy](https://github.com/samstyle/Xpeccy) builds `20260809` to `20260811b`, by
SAM style. The base was build `20260807`.

- **ZX Evo (TSConf) interrupts:** its own handler for them, the line and DMA sources work, and a
  heavy screen no longer freezes the machine. *Synchronization* used to stop three and a half
  minutes in. It supersedes the fix we made in 2026.0.

- **ZX Evo (TSConf) reads the PC keyboard** as well as the ZX matrix, the way PentEvo already
  did.

- **PentEvo:** virtual DOS and NMI memory banks, and write protection per memory page.

- **YM2203:** an envelope rate of 0 now holds forever instead of creeping, and the fastest
  attack rates reach full volume at once. The rates are worked out when a register is written
  rather than on every tick.

- **The build works again with `-DUSEOPENGL=0`.**

## 2026.0 - 2026-08-08

### Added

- **Much lower input lag** - about 20 ms where it used to be about 60 ms, which is the tier the
  other ZX emulators are in. Emulation used to run in bursts the size of the audio buffer and
  the display used to show the oldest of three queued frames; it is paced by a wall-clock timer
  now and shows the newest frame. The new "Low latency" switch in Options - Video is on by
  default; turn it off if the motion looks uneven on a plain 60 Hz display.

- **Memory heat map**: per-cell read, write and exec counters for RAM and ROM, shown in the
  debugger and exported as CSV (also written next to a saved `.sna`). `tools/heatmap_png.py`
  renders the CSV as a PNG.

- **AF and AF' are back in the debugger.** The accumulator is shown as a register pair, the way
  ZX debuggers have always shown it, instead of `A` alone with the flags only as checkboxes. `A`
  and `A'` still resolve by name in watcher expressions and breakpoint conditions. Widening the
  register panel puts each register next to its alternative in a second column.

- **A release runs right after unpacking.** `config/` carries 29 ROM images covering every
  ZX-compatible machine the emulator supports, with a romset and a ready profile for each -
  video geometry, contention, sound chips and the disk interface the machine shipped with - plus
  20 CRT shaders, nine palettes and a default keyboard and gamepad mapping. Everything is named
  after the machine it belongs to: profile `ZX Spectrum +3`, romset `ZX Spectrum +2A/+3 (v4.0)`,
  geometry `ZX +2A/+3`. The defaults are a Spectrum's rather than the code's: an AY-3-8912 at
  1.7734 MHz in ACB stereo on the Sinclair line, a YM2149 at 1.75 MHz in ABC with SounDrive on
  the clones, the real 3.5469 MHz on the 128K family, a 3x picture with a 65% border and a CRT
  filter, Kempston mouse on everywhere. The ROM images and the shaders keep their own licenses,
  separate from the MIT license of the project - see `config/roms/LICENSE`,
  `config/roms/PROVENANCE.md` and `config/shaders/README.md`.

- **Ready-to-run builds for both platforms.** On Windows `packaging\make-dist.ps1` stages the
  binary with the Qt and SDL runtime, `config\` and the docs, and can zip it; presets cover Qt 5
  on x86 and x64 and Qt 6 on x64. On Linux `packaging/make-appimage.sh` packs an AppImage, so
  one file covers Ubuntu, Debian, Fedora, Arch and SteamOS. Both use CMake's own install layout,
  which a `.deb` or `.rpm` built with CPack carries too, and `config/` is part of it - a Linux
  package now starts with the same 16 machine profiles a Windows release has instead of the
  single built-in 48K ROM. Each build also carries the metadata its platform expects and neither
  had before: product name, version, description and copyright on the Windows binary,
  description, license and documentation in a Linux package.

- **A boot loader for TR-DOS images.** "Add boot" is on by default and now has something to add:
  a `.trd` or `.scl` with no `boot` file of its own gets `config/boot.$B` appended when it is
  opened, so the disk can be started without typing a command. Dimon boot 2024 by Dmitry
  Yurinov - see `config/roms/PROVENANCE.md`.

- **Version scheme**: the tracked `VERSION` file is the only source, and the window title
  carries the whole thing - `Xpeccy+ (2026.0-dev+20260807)` for a development build, `Xpeccy+
  (2026.0)` for a release.

### Changed

- **Renamed to Xpeccy+.** The binary, the desktop entry and the package are `xpeccy-plus`;
  window titles and the exported file headers carry the new name. The configuration files
  themselves are deliberately untouched, so existing settings keep working.

- **Own configuration directory on Linux and macOS**: `~/.config/xpeccy-plus` instead of
  upstream's `~/.config/samstyle/xpeccy`, which the fork still used - installed side by side,
  the two shared one `config.conf`, one set of profiles and one ROM directory, and overwrote
  each other's settings. `$XDG_CONFIG_HOME` is honoured now where it used to be ignored. Nothing
  is migrated: the first run starts from the defaults, and the old directory is left alone -
  point `--confdir` at it to keep using the old settings. Windows is unaffected, its
  configuration has always lived next to the binary.

- **"Preset" in the romset editor** now fills in the names of the bundled images instead of
  names from the author's own machine.

- **The sources mirror the runtime layout**: `conf/` became `config/`, the same shape the
  emulator expects next to the binary. The built-in emergency defaults, used when no
  configuration is found at all, moved to `res/fallback/`.

### Fixed

- **Tape did not start for loaders that bypass the ROM routine**, so they had to be started by
  hand.

- **Register fields in the debugger sized themselves wrong**: one fixed width for every machine,
  too wide for a byte register and too narrow for a 32-bit one, and a 32-bit field (`PSW` on
  BK0010) took only a single digit of input. They follow the value and the number base now.

- **ZX Evo (TSConf) drew nothing but black.** The window into the FPGA at the address in `#15AF`
  was still tested as `flag & 0x10` after that flag became a `bool`, so it never opened: nothing
  could reach the palette or the sprite file. Loading screens, sprites and backgrounds were all
  missing. An upstream regression from build `20260418b`.

- **TSConf stalled wherever software drove the line interrupt.** The CPU only accepted an
  interrupt while a frame interrupt was being held, so the line and DMA sources were taken
  roughly once a frame instead of once a scanline, and demos slowed to a stop.

- **TSConf did not get through its boot ROM.** `#21AF` bit 0 is the same ROM select as `#7FFD`
  bit 4, but only the latter was recorded, so the wrong ROM was paged in and the `#3Dxx` entry
  into TR-DOS never fired - the boot ROM looped forever with the stack pointing into ROM.

- **TurboSound had its two chips the wrong way round**: `#FFFD` `#FF` selects the first AY and
  `#FE` the second.

- **The AY could not be detected through port `#FFFD` any more.** Upstream's TSFM work made
  "read the status register" the state every machine powers up in, so a program that probes the
  chip by writing a register and reading it back got a status byte instead: a plain 128K
  reported no sound chip at all. Reading registers is the power-up state again, and the status
  register is only readable where the hardware has one.

- **Crash when switching profiles.** A profile's machine is created on first use, but the
  emulation thread could pick up the profile before that machine existed, and use it while it
  was still being built. Present upstream as well.

- **`--confdir` set up the configuration twice**, which leaked the gamepad controller, added a
  second `default` layout and profile, and left the windows holding values from the first
  configuration. The option is read before anything is initialized now.

- **Windows with no icon of their own** - options, tape, RZX, watcher - had none at all on X11,
  where there is no exe resource to fall back to. The application now carries an icon, which Qt
  hands to every window that does not set one. The Linux desktop entry also points at a path the
  icon theme spec knows, `share/icons/hicolor/128x128/apps`, instead of a flat `share/icons`.

- **The x86 trace log wrote one garbage character in place of the `CS` register**, since the
  value was appended as a character rather than as a hex word. It also broke the Qt 6 build.

- **Link error in MinSizeRel and Debug builds** (`lr_swaph` declared C99 `inline` with no
  external definition).
