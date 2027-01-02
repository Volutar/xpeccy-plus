# Commands and settings

```{index} Console; commands and settings, commands, settings; by name
```

These are the names the [Console](tools.md#console) knows. The
[control port](options-application.md) and the files run with `exec` take the same ones.

- A name on its own shows a setting, and a name with a value sets it: `sound.volume 80`.
- A yes/no setting takes `yes` and `no`, `on` and `off`, `1` and `0`.
- `""` stands for an empty text.
- Names can be typed in capital or small letters.
- A bezel, a shader, a palette or a style can go without its file extension.
- The memory commands except `asm`, and also `setreg`, `press`, `release`, `joy` and `joyb`, take a
  comma between the values too, as BASIC does: `poke 32768,5`.

## Files with commands

```{index} exec, --exec, scripts
```

`exec FILE` runs the commands in a text file, one on each line. A line that begins with `;`
is a comment.

```
; for a video
video.size 3
video.border small
sound.volume 80
open C:/ZX/Games/exolon.tap
```

To run a file at start, add `--exec "exec FILE"` to the
[command line](command-line.md#debugging).

Some settings are marked in the last column of the tables:

- **this computer**: only you can change them, in the Console or in Options. A file with commands,
  `--exec` and the control port cannot. These are the folders and files, the network ports,
  FFmpeg, the automatic start of a recording, and in netplay the lobby, a session at start, guests
  let in without asking and the relay. A file with commands, `--exec` and the control port cannot
  use the `netplay.open` and `netplay.unasked` actions either.
- **host**: in a [netplay](netplay.md) session, a guest cannot change them. A guest cannot use
  the commands that change the machine either.

If a file with commands opens a file on another computer, Xpeccy+ asks you first. It never
opens a shortcut named in such a file. After `quit`, the rest of the file is not run.
The files one command runs can have 10,000 lines and 4 MB in all.

The control port changes no settings while the Options window is open.

Through the control port, `open` with a `.nex` or `.snx` file switches to the ZX Spectrum Next if
the running machine cannot open it. If the running machine cannot open it, and **Opened on** in
[Options > File types](options-file-types.md) is **Ask** or **Keep current**, or if there is no
System/Next here, `open` answers with an error and nothing changes.

## Commands

<!-- the tables below are written by tools/manual.py names -->
<!-- commands -->

| Command | What it does |
|---|---|
| `help [TEXT]` | List commands and settings, or find those about TEXT |
| `info` | Show the version, the start options and the system |
| `open [FILE]` | Open a file, or show the Open window |
| `machine [NAME]` | Switch to a machine, or list them |
| `reset` | Reset the machine |
| `turbo [N]` | Switch the machine's turbo to the next step, or to N |
| `overclock [N]` | Run the CPU N times faster |
| `pause` | Pause the machine |
| `cont` | Resume after a pause |
| `run N` | Run N frames and pause |
| `step` | Run one instruction |
| `toggle NAME` | Switch a yes/no setting, or the pause |
| `cpu` | Show the CPU's name |
| `cpuregs` | Show all registers |
| `getreg REG` | Show a register |
| `setreg REG N` | Set a register |
| `eval EXPRESSION` | Calculate an expression, as in a breakpoint's condition |
| `poke ADR N` | Write a byte |
| `pokew ADR N` | Write a word |
| `memfill ADR COUNT N` | Fill memory with a byte |
| `memcopy FROM COUNT TO` | Copy memory |
| `dump ADR [ROWS]` | Show memory, 16 bytes per row |
| `disasm ADR [ROWS]` | Show memory as instructions |
| `asm ADR INSTRUCTION` | Write an instruction to memory |
| `press KEYS [N]` | Hold keys for N frames, or until release |
| `release KEYS...` | Let go of keys that commands hold (all for everything) |
| `joy BUTTONS [N]` | Hold joystick buttons, such as up+fire, for N frames, or until the next joy |
| `joyb BUTTONS [N]` | Hold the second joystick's buttons for N frames, or until the next joyb |
| `exec FILE` | Run the commands in a text file |
| `clear` | Empty the Console |
| `exit` | Close the Console |
| `quit` | Quit Xpeccy+ |

<!-- end -->

In the Console, the numbers in the memory commands are read as in the
[Debugger](debugger.md): `#8000`, `$8000` and `0x8000` are hex, and `32768` is decimal. An
address can also be a label, or a register as `.HL`. On the control port, a number with no
sign is hex.

## Keys and joysticks

```{index} press, release, joy, joyb, scripts; keys and joysticks
```

`press`, `joy` and `joyb` hold keys and joystick buttons for a script, or for you in the Console.
With a number, they are held for that many frames of the machine, from 1 to 3000. Without one,
they are held until you let go of them. The number is always decimal.

| For example | What it does |
|---|---|
| `press p 5` | holds P for 5 frames |
| `press o` | holds O |
| `release o` | lets go of O |
| `release o p` | lets go of O and P |
| `joy right+fire` | holds right and fire until the next `joy` |
| `joy none` | lets go of the joystick |
| `release all` | lets go of everything |

- **Keys** are digits and small letters, `E` for Enter, `C` for Caps Shift, `S` for Symbol Shift
  and `_` for Space. Those written together are pressed together, and each can be let go of on
  its own: after `press SE`, `release E` leaves Symbol Shift down.
- **The joystick** takes `up`, `down`, `left`, `right`, `fire` and `fire2` to `fire4`, joined by
  `+`. A ZX Spectrum Next also has `x`, `y`, `z` and `mode`. Each `joy` takes the place of the
  one before it: after `joy right`, `joy right+fire` adds fire, and `joy right` lets go of it.
- **The NMI button** is `press nmi 4`. Held longer, it can call the NMI again and again, as the
  real button does.
- **A key of the PC keyboard**, for a ZX Evolution or a ZX Spectrum Next, is `pc:` and its name
  in the keyboard layout: `press pc:F1`, `press pc:UP`, `press pc:ENT`.

A command does not wait for its keys to go up, so keys and a joystick can be held at once. The
frames are the machine's: a press lasts as long in Fast Mode, and a pause stops the count. A
reset, a snapshot, another machine or a rewind lets go of everything. A script that ends or loses
its connection does not, so start a script with `release all`.

`release` lets go only of what the commands hold, never of a key under your finger. The same key
pressed again at once may look to the machine like one long press, so leave it some frames between
two of them.

The joystick has to be on in **Options > Machine**. In netplay these are your own keys and
joystick, for a guest as well. What a guest holds stays down when the host resets the machine.

## Running frame by frame

```{index} run, scripts; frame by frame, scripts; control port
```

`run N` runs N frames of the machine, from 1 to 100000, and pauses it. On the control port the
answer comes when the machine has stopped, so a script can press a key, run on, read the memory
and decide what to do next:

```
release all
run 1
quick.save
press o
run 25
dump 8000
release o
run 1
```

- The first `run 1` stops the machine at the end of a frame.
- A key pressed while the machine is paused is down from the first frame of the run.
- From the same snapshot, the same commands give the same result every time.
- It runs at the speed that is set. Turn **Fast Mode** on for the fastest run: unlike other
  pauses, `run` does not turn it off.
- If you pause the machine or open the Options window, or if the Debugger stops it, the run ends,
  says after how many frames, and leaves the machine paused. If DeZog stops it, the run ends too,
  and DeZog's Continue runs the machine on.
- It does not work in a netplay session, in a file run with `exec`, or with `--exec`.

Each command on the control port ends with a new line. Several can be sent at once: they run one
after another, and those after `run` wait for it. Keep the connection open until the last answer.

## Actions

Each of them does what its [hotkey](hotkeys.md) does.

<!-- actions -->

| Name | What it does |
|---|---|
| `options` | Options |
| `hotkeys` | Hotkey List |
| `debugger` | Debugger |
| `fast` | Fast Mode |
| `rewind` | Rewind (Hold) |
| `ffwd` | Fast Forward |
| `slowmo` | Slow Motion |
| `time.faster` | Faster |
| `time.slower` | Slower |
| `save` | Save |
| `fastsave` | Save Changed Disks |
| `mouse.grab` | Grab Mouse |
| `keyboard.grab` | Grab Keyboard |
| `keyboard.basic` | Type BASIC by Letters |
| `keyboard` | Virtual Keyboard |
| `tapewin` | Tape Player |
| `padwin` | Gamepads |
| `cheats` | Cheats |
| `library` | Online Library |
| `slideshow` | Slide Show |
| `rzxwin` | RZX Player |
| `scrwin` | Screen |
| `sndwin` | Sound Chips |
| `heatwin` | Heat Map |
| `dotaddr` | Dot Address |
| `console` | Console |
| `volume.up` | Volume Up |
| `volume.down` | Volume Down |
| `mute` | Mute |
| `tape.play` | Tape Play/Stop |
| `tape.rec` | Tape Record/Stop |
| `scrshot` | Screenshot |
| `scrshot.combo` | Screenshot Series |
| `scrshot.copy` | Screenshot to Clipboard |
| `size.x1` | Size x1 |
| `size.x2` | Size x2 |
| `size.x3` | Size x3 |
| `size.x4` | Size x4 |
| `size.x5` | Size x5 |
| `size.x6` | Size x6 |
| `fullscreen` | Fullscreen |
| `borderless` | Borderless Window |
| `ratio` | Keep Aspect Ratio |
| `intscale` | Integer Scale |
| `crisptext` | Crisp Text |
| `watches` | Watches |
| `osd` | Indicators and OSD |
| `menubar` | Menu Bar |
| `antiflicker` | Anti-flicker |
| `nmi` | NMI |
| `reset.48` | Reset to 48K |
| `reset.128` | Reset to 128K |
| `reset.dos` | Reset to DOS |
| `reset.service` | Reset to Service |
| `reset.hard` | Hard Reset |
| `divmmc` | divMMC On/Off |
| `overclock.up` | Overclock Up |
| `overclock.down` | Overclock Down |
| `video.rec` | Record Video |
| `rzx.rec` | RZX: Record |
| `rzx.continue` | RZX: Open and Continue |
| `rzx.bookmark` | RZX: Add Bookmark |
| `rzx.rollback` | RZX: Rollback to Bookmark |
| `rzx.finalize` | RZX: Stop and Finalize |
| `rzx.finalize.file` | RZX: Finalize File |
| `write.wav` | Record Sound to WAV |
| `reload.shader` | Reload Shader |
| `reload` | Reload |
| `side.next` | Next Tape or Disk |
| `side.prev` | Previous Tape or Disk |
| `card.eject` | SD Card: Eject |
| `card.refresh` | SD Card: Refresh |
| `disk.door` | Disk: Open or Shut the Door |
| `recent` | Recent Files |
| `favorite.add` | Add to Favorites |
| `quick.save` | Quick Save |
| `quick.load` | Quick Load |
| `quick.undo` | Undo Quick Load |
| `resume` | Resume Last Session |
| `save.history` | Save History |
| `tape.start` | Tape Rewind to Start |
| `netplay.host` | Netplay: Host |
| `netplay.join` | Netplay: Join |
| `netplay.players` | Netplay: Players |
| `netplay.draw` | Netplay: Draw |
| `netplay.observeall` | Netplay: Everyone Observes |
| `netplay.open` | Netplay: Take New Guests |
| `netplay.unasked` | Netplay: Let In Without Asking |
| `netplay.leave` | Netplay: Leave |

<!-- end -->

## Settings

<!-- settings -->

### Picture

| Name | Values | What it is |
|---|---|---|
| `video.size` | 1-6 | Window size |
| `video.fullscreen` | yes, no | Fullscreen |
| `video.ratio` | yes, no | Keep the aspect ratio, or stretch to fill |
| `video.integerscale` | yes, no | Scale by whole pixels only |
| `video.border` | `no`, `tiny`, `small`, `medium`, `full`, `overscan` | Border size |
| `video.crisptext` | `no`, `auto`, `always` | Redraw small text sharper |
| `video.antiflicker` | 0-100 | Anti-flicker strength, % |
| `video.antiflicker.mode` | `2-frames`, `2-adaptive`, `3-frames`, `3-adaptive` | Anti-flicker method |
| `video.antiflicker.gamma` | 1-3 | Gamma used to blend frames |
| `video.antiflicker.ahead` | yes, no | Use frames run ahead for Anti-flicker |
| `video.grayscale` | yes, no | Black and white picture |
| `video.palette` | a palette, or `default` | Color palette |
| `video.shader` | a shader, or `none` | Display shader |
| `video.shader.preset` | a preset of the shader, or `none` | The shader's preset |
| `video.shader.flat` | yes, no | Turn off the shader's screen curvature |
| `video.sidefill` | `black`, `edges`, `mirror`, `letterbox` | What fills the sides of the picture |
| `video.sidefill.border` | yes, no | Show the machine's border beside the picture first |
| `video.sidefill.blur` | 0-16 | Side fill's blur |
| `video.sidefill.brightness` | 10-100 | Side fill's brightness, % |
| `video.sidefill.fade` | 0-100 | Darker towards the screen's edge, % |
| `video.sidefill.edge` | 0-32 | Soft edge beside the picture, dots |
| `video.sidefill.stretch` | 0-100 | Mirror's stretch, % |
| `video.bezel` | a bezel, or `none` | Monitor bezel around the picture |
| `video.bezel.depth` | 10-120 | How deep the screen sits in the bezel |
| `video.bezel.ring` | 0-30 | Black rim around the glass |
| `video.bezel.glass` | 0-60 | Glass corner radius |
| `video.bezel.slope` | 0-60 | Slope corner radius |
| `video.bezel.corner` | 0-60 | Outer corner radius |
| `video.bezel.reflect` | 0-100 | Picture reflected in the bezel, % |
| `video.bezel.blur` | 0-100 | How fast the bezel's reflection blurs, % |
| `video.bezel.zoom.x` | 0-100 | Horizontal zoom into the picture, % |
| `video.bezel.zoom.y` | 0-100 | Vertical zoom into the picture, % |
| `video.bezel.behind` | `none`, `carbon`, `hexagons`, `hexagons-lit`, `picture`, `hexagons-rainbow` | What is behind the bezel |
| `video.bezel.light` | text | Color of the light in the hexagons, as #rrggbb |
| `video.bezel.inside` | yes, no | Bezel as wide as the window |
| `video.bezel.dark` | yes, no | Bezel in a dark room |
| `video.vsync` | yes, no | Wait for the display's refresh |
| `video.lowlatency` | yes, no | Show each frame at once |
| `video.frameskip` | yes, no | Skip frames when the computer is too slow |
| `video.runahead` | 0-2 | Frames to run ahead |

### Time

| Name | Values | What it is |
|---|---|---|
| `time.slowmo` | `2`, `4`, `8` | Slow motion, times slower |
| `time.slowmo.hold` | `toggle`, `hold`, `hybrid` | How the Slow motion key works |
| `time.ffwd` | `2`, `4`, `8`, `16` | Fast forward, times faster |
| `time.ffwd.hold` | `toggle`, `hold`, `hybrid` | How the Fast forward key works |
| `time.fast.hold` | `toggle`, `hold`, `hybrid` | How Fast mode's key works |
| `time.fast.picture` | `raster`, `whole` | Picture in Fast mode |
| `time.fast.fps` | 1-100 | Frames a second shown in Fast mode |
| `time.rewind` | yes, no | Allow rewind |
| `time.rewind.step` | 1-50 | Frames between rewind points |
| `time.rewind.secs` | 5-300 | Seconds kept for rewind |

### Windows

| Name | Values | What it is |
|---|---|---|
| `window.menubar` | yes, no | Menu bar |
| `window.toolbar` | yes, no | Toolbar |
| `window.toolbar.icons` | `auto`, `16`, `24` | Toolbar icon size |
| `window.toolbar.locked` | yes, no | Toolbar buttons stay where they are |
| `window.statusbar` | yes, no | Status bar |
| `window.ontop` | yes, no | Always on top |
| `window.borderless` | yes, no | Borderless window |
| `window.pointer.hide` | yes, no | Auto-hide the pointer |
| `window.style` | a style, or `system` | Style of the windows |

### Signs over the picture

| Name | Values | What it is |
|---|---|---|
| `osd.show` | yes, no | Indicators and OSD, all at once |
| `osd.icons` | `auto`, `16`, `24` | Size of the signs |
| `osd.mouse` | yes, no | Mouse sign |
| `osd.joystick` | yes, no | Joystick sign |
| `osd.keys` | yes, no | Keyboard scan sign |
| `osd.tape` | yes, no | Tape sign |
| `osd.disk` | yes, no | Disk sign |
| `osd.messages` | yes, no | Messages over the picture |
| `osd.font` | text | Font over the picture, as name,size,bold, or default |
| `osd.fps` | yes, no | FPS sign |
| `osd.halt` | yes, no | HALT sign |
| `osd.clock` | yes, no | CPU clock sign |
| `osd.fade` | yes, no | Signs and messages fade away |
| `osd.snownotice` | yes, no | Say when a game snows |
| `osd.input` | yes, no | Input overlay |
| `osd.input.keys` | yes, no | Keyboard in the input overlay |
| `osd.input.joystick` | yes, no | Joystick in the input overlay |
| `osd.input.mouse` | yes, no | Mouse in the input overlay |
| `osd.input.source` | `auto`, `reads`, `host` | Input overlay shows the machine's reads, or your keys |
| `osd.input.pos` | `bottom-left`, `bottom`, `bottom-right`, `top-left`, `top`, `top-right` | Input overlay's place |
| `osd.input.size` | 20-90 | Input overlay's size, % of the picture |
| `osd.input.opacity` | 20-100 | Input overlay's opacity, % |

### Watches

| Name | Values | What it is |
|---|---|---|
| `watches.osd` | yes, no | Watches over the picture |

### Screenshots

| Name | Values | What it is | Only |
|---|---|---|---|
| `shot.dir` | text | Folder for screenshots | this computer |
| `shot.format` | `bmp`, `hobeta`, `jpg`, `png`, `scr` | Screenshot format |  |
| `shot.count` | 0-99 | Screenshots in a series |  |
| `shot.interval` | 0-99 | Frames between a series' shots |  |
| `shot.noborder` | yes, no | Shots without the border |  |
| `shot.source` | `picture`, `screen` | The machine's picture, or the screen as shown |  |
| `shot.scale` | 1-4 | Scale of the machine's picture |  |
| `shot.name` | text | Screenshot file name |  |

### Video recording

| Name | Values | What it is | Only |
|---|---|---|---|
| `rec.ffmpeg` | text | Path to FFmpeg | this computer |
| `rec.dir` | text | Folder for videos | this computer |
| `rec.source` | `picture`, `screen` | The machine's picture, or the screen as shown |  |
| `rec.scale` | 1-8 | Scale of the machine's picture |  |
| `rec.fps` | `machine`, `50`, `60`, `nominal` | Frame rate of videos |  |
| `rec.container` | `mp4`, `mkv` | Video file format |  |
| `rec.codec` | `h264`, `h265`, `ffv1`, `h264_nvenc`, `h265_nvenc`, `h264_amf`, `h265_amf`, `h264_qsv`, `h265_qsv`, `av1`, `av1_nvenc`, `av1_amf`, `av1_qsv` | Video codec |  |
| `rec.chroma` | `auto`, `420`, `444` | Color subsampling |  |
| `rec.crf` | 0-51 | Quality, lower is better |  |
| `rec.preset` | `ultrafast`, `superfast`, `veryfast`, `faster`, `fast`, `medium`, `slow` | Encoder speed |  |
| `rec.fps60` | yes, no | Play 50 FPS machines at 60 |  |
| `rec.keeppitch` | yes, no | Keep the sound's pitch in videos at 60 FPS |  |
| `rec.autostart` | yes, no | Start recording by itself | this computer |
| `rec.autostart.at` | text | Where recording starts by itself | this computer |
| `rec.autostop` | yes, no | Stop recording by itself |  |
| `rec.autostop.at` | text | Where recording stops by itself |  |
| `rec.name` | text | Video file name |  |
| `rec.audio` | `aac`, `opus`, `auto` | Sound codec |  |
| `rec.abitrate` | 64-512 | Sound bitrate, kbps |  |
| `rec.extra` | text | More FFmpeg options | this computer |
| `rec.override.video` | text | FFmpeg options in place of the video ones | this computer |
| `rec.override.sound` | text | FFmpeg options in place of the sound ones | this computer |

### Sound

| Name | Values | What it is | Only |
|---|---|---|---|
| `sound.enabled` | yes, no | Sound |  |
| `sound.volume` | 0-100 | Master volume, % |  |
| `sound.mute` | yes, no | Mute |  |
| `sound.volume.beep` | 0-200 | Beeper volume, % |  |
| `sound.mute.beep` | yes, no | Mute Beeper |  |
| `sound.volume.tape` | 0-200 | Tape volume, % |  |
| `sound.mute.tape` | yes, no | Mute Tape |  |
| `sound.volume.ay` | 0-200 | PSG volume, % |  |
| `sound.mute.ay` | yes, no | Mute PSG |  |
| `sound.volume.gs` | 0-200 | General Sound volume, % |  |
| `sound.mute.gs` | yes, no | Mute General Sound |  |
| `sound.volume.sdrv` | 0-200 | DAC volume, % |  |
| `sound.mute.sdrv` | yes, no | Mute DAC |  |
| `sound.volume.saa` | 0-200 | SAA1099 volume, % |  |
| `sound.mute.saa` | yes, no | Mute SAA1099 |  |
| `sound.lowcut` | yes, no | Low cut (DC) |  |
| `sound.highcut` | yes, no | High cut (anti-alias) |  |
| `sound.board` | `machine`, `off`, `speaker`, `tv`, `plus3`, `evo`, `scorpion`, `atm`, `piezo`, `lp5k` | Board filter |  |
| `sound.psg.layout` | `machine`, `mono`, `abc`, `acb`, `bac`, `bca`, `cab`, `cba` | PSG stereo layout |  |
| `sound.separation` | 0-100 | Stereo width, % |  |
| `sound.output` | `NULL`, `SDL` | Sound output |  |
| `sound.rate` | `48000`, `44100` | Sample rate, Hz |  |
| `sound.rate.auto` | yes, no | Use the device's sample rate |  |
| `sound.latency` | 10-150 | Sound buffer, ms |  |
| `sound.latency.auto` | yes, no | Adjust the latency automatically |  |
| `sound.drive` | yes, no | Drive sound |  |
| `sound.drive.volume` | 0-200 | Drive sound volume, % |  |
| `sound.drive.pack.5.25` | `fdd35`, `fdd525` | Sound set for 5.25" drives, or a folder of sounds | this computer |
| `sound.drive.pack.3.5` | `fdd35`, `fdd525` | Sound set for 3.5" drives, or a folder of sounds | this computer |
| `sound.gs.reset` | yes, no | Reset General Sound with the machine | host |
| `sound.gs.stereo` | yes, no | General Sound in stereo |  |
| `sound.gs.neogs.rom` | text | NeoGS ROM file | host, this computer |

### Tapes

| Name | Values | What it is | Only |
|---|---|---|---|
| `tape.speed` | 95-105 | Tape speed, % | host |
| `tape.autoplay` | yes, no | Auto play and stop | host |
| `tape.fast` | yes, no | Fast loading | host |
| `tape.flash` | yes, no | Load standard blocks at once | host |
| `tape.edge` | yes, no | Speed up turbo loaders | host |
| `tape.rewind` | yes, no | Play starts a finished tape again | host |
| `tape.rewind.set` | yes, no | Play continues a finished tape with the next one of its set | host |
| `tape.export.rate` | `0`, `44100`, `48000`, `96000`, `192000` | WAV export's sample rate, 0 is auto |  |
| `tape.export.bits` | `16`, `8` | WAV export's bits |  |
| `tape.export.level` | 1-100 | WAV export's level, % |  |
| `tape.export.lead` | 0-10000 | Silence before the WAV export's sound, ms |  |
| `tape.export.tail` | 0-10000 | Silence after the WAV export's sound, ms |  |

### Disks

| Name | Values | What it is | Only |
|---|---|---|---|
| `disk.fast` | yes, no | Fast disk access | host |
| `disk.interleave` | 1-8 | Sector interleave of new TR-DOS disks | host |
| `disk.boot` | `off`, `file`, `menu` | What a TR-DOS disk with no boot file starts |  |
| `disk.boot.file` | text | Boot file, or empty for boot.$B in the config folder | this computer |
| `disk.boot.color` | text | Color of the TR-DOS file menu, as #rrggbb |  |

### Disk and tape files

| Name | Values | What it is |
|---|---|---|
| `media.autosave` | yes, no | Save changed disks and tapes automatically |

### Online Library

| Name | Values | What it is |
|---|---|---|
| `library.source` | `zxdb`, `zxart` | Where the Online Library searches |
| `library.screens` | yes, no | Screens in the Online Library |

### Slide show

| Name | Values | What it is |
|---|---|---|
| `slideshow.rating` | 1-5 | Lowest rating of the Slide Show's pictures |
| `slideshow.from` | 0-2100 | First year of the Slide Show's pictures, 0 for any |
| `slideshow.to` | 0-2100 | Last year of the Slide Show's pictures, 0 for any |
| `slideshow.seconds` | 2-3600 | Seconds each picture of the Slide Show stays |
| `slideshow.names` | yes, no | Names in the Slide Show |
| `slideshow.order` | `random`, `best`, `year` | Which picture of the Slide Show is next |
| `slideshow.music` | `off`, `best`, `scene`, `games`, `ay`, `beeper`, `exotic` | Music of the Slide Show |

### Cheats

| Name | Values | What it is |
|---|---|---|
| `cheats.offer` | yes, no | Offer cheats for the games Xpeccy+ knows |

### Folders used as disks

| Name | Values | What it is |
|---|---|---|
| `folder.write` | yes, no | Write to folders used as disks |
| `folder.trash` | yes, no | Move files deleted from folder disks to the trash |

### Saves

| Name | Values | What it is | Only |
|---|---|---|---|
| `saves.pergame` | yes, no | Keep saves in a folder for each game |  |
| `saves.quick.keep` | 1-99 | Quick saves kept |  |
| `saves.media` | `links`, `carry` | Keep tapes and disks inside saves, or only link them |  |
| `saves.snapshot.media` | `ask`, `carry`, `links` | Keep tapes and disks inside snapshots, or only link them |  |
| `saves.snapshot.load` | yes, no | Open a snapshot's tape and disks |  |
| `saves.exit` | yes, no | Save on exit |  |
| `saves.exit.keep` | 1-99 | Saves on exit kept |  |
| `saves.auto` | yes, no | Save every few minutes |  |
| `saves.auto.minutes` | 1-60 | Minutes between autosaves |  |
| `saves.auto.keep` | 1-99 | Autosaves kept |  |
| `saves.folder` | text | Folder for saves, "" for the default one | this computer |
| `saves.clean` | yes, no | Delete old saves at start |  |
| `saves.clean.days` | 1-999 | Days after which a save is old |  |
| `saves.keep.one` | yes, no | Always keep a game's newest save |  |

### Keyboard, mouse and gamepads

| Name | Values | What it is |
|---|---|---|
| `input.mouse.swap` | yes, no | Swap mouse buttons |
| `input.mouse.sensitivity` | 0.1-1.9 | Mouse sensitivity |
| `input.keymap` | a layout, or `machine` | Keyboard layout |
| `input.keyboard.typing` | yes, no | Keys type the symbols printed on them |
| `input.keyboard.basic` | yes, no | 48 BASIC is typed letter by letter |
| `input.keyboard.ghosting` | `off`, `solo`, `machine` | Keyboard ghosting |
| `input.gamepad.deadzone` | 0-100 | Gamepad 1 dead zone, % |
| `input.gamepad.layout` | `xbox`, `six` | Gamepad 1 is an Xbox or a six-button pad |
| `input.gamepad.deadzone2` | 0-100 | Gamepad 2 dead zone, % |
| `input.gamepad.layout2` | `xbox`, `six` | Gamepad 2 is an Xbox or a six-button pad |
| `input.gamepad.files` | yes, no | Use the gamepad files that come with games |

### Virtual keyboard

| Name | Values | What it is |
|---|---|---|
| `keywin.dock` | yes, no | Virtual keyboard under the window |
| `keywin.skin` | a skin | Virtual keyboard skin |
| `keywin.plain` | `black`, `white`, `magenta`, `washed` | Skin color when the skin goes by machine |
| `keywin.bymachine` | yes, no | Choose the skin by machine |
| `keywin.hover` | yes, no | Highlight the key under the pointer |

### Debugger

| Name | Values | What it is |
|---|---|---|
| `debugger.data.rows` | 1-16 | Bytes in a DB line |
| `debugger.data.words` | 1-16 | Words in a DW line |
| `debugger.data.text` | 1-128 | Characters in a text line |
| `debugger.stack.offset` | -16-16 | First offset in the stack panel, even |
| `debugger.labels.image` | yes, no | Load an image's labels with it |
| `debugger.labels.rom` | yes, no | Names of ROM routines |
| `debugger.labels.sysvars` | yes, no | Names of system variables |
| `debugger.session.machine` | yes, no | Save the machine in a session |
| `debugger.session.images` | yes, no | Save the tape and disks in a session |
| `debugger.numbers` | `hash`, `dollar`, `suffix`, `decimal` | How numbers look: #FFFF, $FFFF, FFFFh or 65535 |
| `debugger.numbers.tips` | yes, no | Tips on numbers |
| `debugger.show.ports` | yes, no | Ports in the side panel |
| `debugger.show.signals` | yes, no | Signals in the side panel |
| `debugger.show.ray` | yes, no | The beam in the side panel |
| `debugger.show.frame` | yes, no | The frame in the side panel |
| `debugger.font` | text | Debugger font, as name,size |

### Application

| Name | Values | What it is | Only |
|---|---|---|---|
| `app.start` | `last`, `ask`, `this`, `resume` | Machine at start |  |
| `app.start.machine` | a machine's name, as `machine` lists them | The machine that "this" starts |  |
| `app.autorun` | `mount`, `run`, `ask` | Mount or run a tape or disk you open |  |
| `app.savepaths` | yes, no | Remember tapes and disks |  |
| `app.exit.confirm` | yes, no | Confirm exit |  |
| `app.single` | yes, no | Allow only one running copy |  |
| `app.pause.inactive` | yes, no | Pause in the background |  |
| `app.pause.menu` | yes, no | Pause while a menu is open |  |
| `app.pause.resume` | yes, no | Any key resumes |  |
| `app.control` | yes, no | Control port | this computer |
| `app.control.port` | 1-65535 | Control port's number | this computer |
| `app.dezog` | yes, no | DeZog port | this computer |
| `app.dezog.port` | 1-65535 | DeZog port's number | this computer |
| `app.update.check` | `day`, `week`, `never` | Check for updates |  |
| `app.update.channel` | `releases`, `development` | Update channel |  |

### Netplay

| Name | Values | What it is | Only |
|---|---|---|---|
| `netplay.server` | text | Lobby address, "" for the default one | this computer |
| `netplay.name` | text | Your name |  |
| `netplay.session` | text | Session name |  |
| `netplay.relayonly` | yes, no | Hide your address by connecting only through a relay | this computer |
| `netplay.guestpause` | `no`, `yes`, `ask` | Guests may pause |  |
| `netplay.marksshot` | yes, no | Marks in screenshots and video |  |
| `netplay.hostatstart` | yes, no | Host a session at start | this computer |
| `netplay.admitall` | yes, no | Let guests in without asking | this computer |
| `netplay.sessionend` | `host`, `mine` | Keep the host's machine after a session, or return to yours |  |
| `netplay.guestlost` | `go`, `players`, `anyone` | Go on or wait when a guest loses the connection |  |
| `netplay.guestlost.wait` | `30`, `60`, `300`, `0` | Seconds to wait for a lost guest, 0 for no limit |  |

### Event log

| Name | Values | What it is | Only |
|---|---|---|---|
| `log.enabled` | yes, no | Write the event log |  |
| `log.console` | yes, no | Write the log to the terminal too |  |
| `log.level` | `error`, `warn`, `info`, `debug`, `trace` | Log level |  |
| `log.groups` | text | Log levels of groups, as video:debug,net:off |  |
| `log.dir` | text | Folder for logs, "" for the default one | this computer |

<!-- end -->
