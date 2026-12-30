# The machine definition format

What a machine is, as the loader reads it today (`src/xcore/machines.cpp`). This describes the
files, not a plan for them: where it disagrees with the code, the code is right.

## Where the files are

One file per machine, named by its id - `pent.conf` is the machine `pent`. There is no `id`
key; the file name is it. Ids are lowercase ASCII, digits and `-`, because an id is a file
name, a section name and a command-line argument.

- **What ships**: `res/machines/*.conf`, compiled into the binary as Qt resources.
- **What the user has**: `machines/*.conf` in the config directory (`--confdir`, otherwise
  `config/` beside the executable).

The two are read apart and combined per id:

- a user file whose id **is** a built-in one is a **patch over it** - the built-in definition
  is read first, the user's lines on top. A shipped fix still reaches the machine, and
  deleting the user file puts it back as it comes.
- a user file with an id of **its own** is a machine of its own. It names `inherit`.

The user's files are written by the emulator itself (Options -> Machine), holding only what
differs from the machine as it ships. They are ordinary text in UTF-8 and can be edited by
hand; a file that is not valid UTF-8, as earlier builds wrote them, is read in the system's
code page.

## Inheritance

`inherit = <id>` in `[machine]` builds that machine first and applies this file's lines over
it, ROM set and all. It is how the definitions are written - a `+2` is a `128K` with two lines
changed - and it goes at most eight deep.

**What is inherited is the parent as it *ships*, never the parent with the user's patch on it.**
Otherwise changing the 128K would move the +2 with it, which nobody asked for. For the same
reason a machine of the user's own is a snapshot: it is written out against the stock parent
and carries what that parent was patched with as its own.

## Sections and keys

Six sections. A key in the wrong section is not found, and a section that is not one of these
is skipped without a word.

### `[machine]`

| key | value | |
|---|---|---|
| `name` | text | what the machine is called in the list |
| `family` | text | groups the list; a change of family draws a separator |
| `inherit` | machine id | see above |
| `hw` | `HardWare.name` | the emulation core, looked up by `findHardware()` |
| `cpu` | `cpuCore.name` | `Z80`, `Z80N` (the Next's), or `name@library` for a core from a library |
| `cpu.frq` | Hz | the board's crystal; the dot clock comes off it too, so it sets the frame rate |
| `cpu.turbo` | list, `1,2,4` | the turbo steps this board has, x1 first. A board that switches turbo from a port sets it itself; on one whose turbo is a switch on the case, Alt+T is the switch |
| `memory` | KB | fitted to what the core can page (on the ZXM-Phoenix 1024 is the board with one SIMM, 128 its XP21 jumper closed). The 48K and ALF take 48 (16K of their 64K address space is ROM); 64 reads the same |
| `ram.cold` | hex groups | what RAM holds at power-on, `ff*8 00*8` style; absent leaves it alone |
| `ram.noise` | 0..1000 | bytes per thousand that come up wrong in that pattern |
| `reset` | `basic128` `basic48` `dos` `shadow` | which ROM a reset lands in |
| `issue` | `3` `2` `none` | what bit 6 of `#FE` reads with no tape playing: bit 4 of the last `OUT #FE` (issue 3), bit 4 or bit 3 (issue 2), or nothing at all (`none`, the +2A/+3) |
| `ear.rc` | yes/no | bit 6 keeps reading 1 for a while after bit 4 drops, as the 48K's ear input does; measured on the 48K only |
| `contio` | yes/no | contended i/o |
| `contmem` | yes/no | contended memory |
| `scrp.wait` | yes/no | Scorpion ZS 256: an opcode fetch from RAM starts on an even T-state |
| `builtin` | `disk` `ide` `clock` | controllers on the board itself: the options lock them. Read from the definition, never written back |
| `clock` | `none` `gluk` | a clock chip: Mr Gluk's, on `#EFF7` bit 7, `#DFF7` (address) and `#BFF7` (data); the Pentagon, Pentagon 1024 SL and ZXM-Phoenix cores only. `builtin = clock` fits it whatever this says |
| `zifi` | `none` `esp` | what is on the ZX Evolution's ZiFi, the FIFOs its AVR keeps at `#xxEF`: `esp`, the emulated ESP-01 Wi-Fi module; with `none` nothing answers those ports. The TSConf core only |
| `snapshot` | `core` `plus2` | what a snapshot names the machine as where its core does not say: a +2 runs on the 128K's core |
| `shadow` | `no` `robik` | RAM under the ROM, and how it is switched in: `robik`, 16K that any IN or OUT on port `#0F` swaps with the ROM, every write to `#0000-#3FFF` going into it; the Robik core at 48 only (at 128 it has `#7FFD` and the Pentagon 128's ROMs in banks 0-3 instead). `yes` reads as `robik` |

### `[video]`

| key | value | |
|---|---|---|
| `geometry` | layout name | from `layouts.conf`; `ULA.48` if the name is not there |
| `contPattern` | number | which contention table the ULA uses |
| `earlyTiming` | yes/no | |
| `4t-border` | yes/no | |
| `snow` | yes/no | the ULA snow effect |
| `snow.crash` | yes/no | ...and RAM that cannot take it: hangs or resets |
| `floatbus` | `none` `ula` `asic` `attr` | what a port nothing answers reads back: `#FF`, the byte the 48K/128K ULA is fetching, the same on a +2A/+3 gate array (its own ports, paging on, bit 0 forced), or the clones' port `#FF`, which gives the attribute of the cell being shown |
| `border.min` | `no` `tiny` `small` `medium` `full` `overscan` | the least border shown whatever the border size says, for a machine whose own screen modes are bigger than 256x192. Read from the definition, never written back |
| `border.any` | yes/no | `yes`: any border size can be picked, under `border.min` too (default `no`). View > Border > Allow Smaller Sizes |
| `ULAplus` | yes/no | |
| `DDpal` | yes/no | Profi's own palette registers |
| `bright` | yes/no | the Robik: BRIGHT wired, two levels as on a 48K; `no` is every color bright, as the factory board |
| `cell.edges` | yes/no | the Robik: a half-dot in the old attribute's colors where a cell's attribute changes |

### `[sound]`

| key | value | |
|---|---|---|
| `psg.count` | 0..3 | AY/YM chips (TurboSound) |
| `psg.type` | `none` `ay` `ym` `ym2203` `fuller` | `fuller` is the Fuller Box: one AY on `#3F` and `#5F`, not on `#FFFD` and `#BFFD`, for a `psg.count` of 1 or more; on the 48K only, an `ay` elsewhere |
| `psg.frq` | MHz | an AY's clock, absent or 0 is Auto: half the CPU's `cpu.frq`, 1.63819 for a `fuller`; a `ym2203` runs at twice it |
| `psg.stereo` | `mono` `abc` `acb` `bac` `bca` `cab` `cba` | the board's layout, its spec: heard while the machine's `psg.layout` or, with none, config.conf's `[SOUND]` one is `spec` / `machine` (the default) |
| `soundrive` | `none` `covox` `soundrive1` `soundrive2` | |
| `gs` | yes/no | General Sound |
| `saa` | yes/no | SAA1099 |
| `beeper` | `line` `speaker` `tv` `plus3` `evo` `scorpion` `atm` `piezo` `lp5k` | what the beeper and the tape sound through, and with `tv` and `plus3` the PSG too (`BEEP_*`, `snd_beep_flt`, `snd_mix_flt`); heard while the machine's `board.filter` or, with none, config.conf's `[SOUND]` one is `spec` / `machine`; absent is `line`, no filter |
| `beeper.mic` | yes/no | bit 3 (MIC) is heard with the beeper, at a tenth of bit 4, as on a ULA |
| `psg.layout` | `spec` `mono` `abc` `acb` `bac` `bca` `cab` `cba` | the user's own over the Sound page's (config.conf's `[SOUND] psg.layout`), never in a stock file; `spec` is `psg.stereo`, as is an order that names it; absent or `global` is the Sound page's (`conf.snd.own`, `xm_snd_apply`); the ZX Next takes none. The separation is config.conf's for every machine |
| `board.filter` | `spec` `off` `speaker` `tv` `plus3` `evo` `scorpion` `atm` `piezo` `lp5k` | the user's own over the Sound page's; `spec` is `beeper` as the board takes it, as is a type that names it; another type takes all of the sound as config.conf's does |

### `[storage]`

| key | value | |
|---|---|---|
| `disk` | `none` `trdos` `plus3` | disk interface |
| `ide` | `none` `nemo` `nemo-a8` `nemo-evo` `smuc` `smuc2` `atm` `profi` | `smuc` the original, its ports only while TR-DOS is paged; `smuc2` a home-made SMUC 2.x, the same ports in any ROM |
| `drives` | 1..4 | floppy drives on the cable, from A; 2 if absent. A drive left out is not there at all: no disk goes in, and a restore finds no track 0 |
| `drive.sound` | `5.25` `5.25-case` `3.5` `3.5-case`, a word a drive from A | what each drive sounds like with Drive Sound on, open or in a case; the last word for the drives after it; `5.25-case` if absent. Not part of the machine: it never moves netplay's signature |

### `[input]`

| key | value | |
|---|---|---|
| `mouse` | yes/no | Kempston mouse |
| `mouse.wheel` | yes/no | |
| `joy` | `none` `kempston` `kempston8`, then `kempston2`, `kempston2-8`, `fuller` or nothing | what answers on `#1F`: nothing (the port reads the floating bus), a Kempston joystick, or one with the extra buttons on d5..d7. The older `joy.buttons = yes` still reads as `kempston8`. A second word, `kempston2`, is a second Kempston, on `#37` with one fire button, and `kempston2-8` one with the extra buttons on d5..d7: `joy = kempston kempston2`; only beside a first Kempston, and not on the ZXM-Phoenix, the Profi, the ALF and the Next. `fuller` is a Fuller joystick, on `#7F`: `joy = kempston fuller`, or the only one, `joy = none fuller`; only the 48K, 128K, +2, +2A and +3 can have it |
| `kbd.scantab` | `none` `xt` `at` `ps2` | which PC keys the machine's keys sit on; `none` leaves the keyboard core's own type |
| `kbd.ghost` | `no` `yes` `plus3` | how the key matrix is wired, for ghosting (Options > Input > Keyboard), `no` if absent: `no` for a keyboard behind a controller, which reads each key alone; `yes` for the 8x5 matrix with no diode per key; `plus3` for the +2A/+3's, with the wires that join two half-rows and the joystick sockets' COM wires |
| `joy.sinclair` | `bus` `matrix` | where the Sinclair joysticks of a gamepad press their keys, `bus` if absent: `bus` as Interface 2 does, beside the matrix, so they never ghost; `matrix` into it, as the +2A/+3's sockets and the Pentagon 1024 SL's do |

### `[rom]`

| key | value | |
|---|---|---|
| `rom0`..`rom4` | `file[:offset[:size]]` | a 16K bank. Offset and size are in KB; size 0 reads as far as the file goes. An empty value empties the bank, which is how a child says "there is nothing here" over a set that has something |
| `gs` | file | the General Sound ROM |
| `font` | file | |
| `banks` | 1..5 | how many 16K ROM banks the core can page; 5 is the Robik's, the Pentagon 128's four and its own V03, which it pages at 48 KB |

A file name with no path is looked for in the ROM directory. A child's `[rom]` block names only
the banks it changes, on top of the set it inherits.

Offset and size are read from the end: only trailing `:` fields that are all digits are
numbers, so a path with colons of its own is a name - `C:/roms/x.rom`, `C:/roms/x.rom:16:16`.
The emulator writes both numbers whenever the name has a colon (`x:16` -> `x:16:0:0`), so a
name ending in `:digits` is never read as an offset.

## Two things that bite

**A key that is absent is not an error - it is the default**, and the defaults are
`mac_defaults()`, not "whatever the last machine had". A definition written without
`psg.type` gets an AY, silently. This is how a whole round of machines once shipped with
their sound cards and hard disks missing.

**Only `[machine]` and `[rom]` warn about a key they do not know.** In the other four
sections an unknown or misspelled key is dropped without a word. Check a new key by starting
the machine in a throwaway `--confdir`, quitting, and looking at what the emulator wrote back.

## Proving a definition is applied

Start the machine in a throwaway `--confdir`, close the window properly (a killed process
saves nothing), and look at `machines/<id>.conf` in that directory. Only what
differs from the definition is written, so **no file at all means every key took**. A key that
was ignored shows up there with the default value.

The one catch: an empty result only proves something when the definition's value differs from
`mac_defaults()`. For a key where the definition happens to repeat the default, put a wrong
value in the file by hand and watch it come back.
