# Machine page

```{index} Machine page
```

![The Machine page](images/options-machine.png)

On this page you set up the running machine. At the top are **Model**, **Memory**, **ROM**
and the **Overclock** slider, and below them the machine's devices in four groups -
**Storage**, **Input**, **Sound** and **Board features**. The {icon}`settings` gear beside a
device opens the rest of its settings.

What you change here is kept for this machine only. {icon}`save-as` **Save machine...**,
{icon}`refresh` **Restore machine** and {icon}`cancel` **Delete this machine** are explained
in [Your own machines](#your-own-machines).

```{index} Memory
```

**Tools > Options...** opens **Options**, and **Machine** is its first page. At the top are:

- **Model** - the machine.
- **Memory** - how much RAM the machine has.
- **ROM** - the ROM files in use. The {icon}`settings` button opens **Machine: ROM**.
- **Overclock** - the slider described in [Overclock](#overclock).
- {icon}`settings` **Advanced settings** - opens **Machine: Advanced Settings** (see
  [Advanced settings](#advanced-settings)).
- {icon}`refresh` **Restore machine**, {icon}`save-as` **Save machine...**,
  {icon}`cancel` **Delete this machine** - see [Your own machines](#your-own-machines).

```{index} machine; devices, Covox, Soundrive, General Sound, SAA1099
```

Below them are the machine's devices, in four groups. Each row has a choice and a
{icon}`settings` gear button. The gear opens the rest of that device's settings, in a window
named after the device, such as **Machine: Floppy Disk**. A gray gear means the device has
nothing more to set. **OK** closes such a window and keeps what you set in it, to take
effect with **Apply**. **Cancel** (or Esc) puts back what the window showed when it opened.

| Group | Row | What it sets |
|---|---|---|
| **Storage** | **Tape** | loading settings; the row shows which are on (see [Tapes](tapes.md)) |
| | **Floppy disk** | the controller: **None**, **Beta Disk (WD1793)** or **+3 (uPD765)**; drives and the TR-DOS ROM in its window (see [Floppy disks](disks.md)) |
| | **Hard disk** | the IDE interface; **Master** and **Slave** in its window (see [Hard disks](sd-hdd.md#hard-disks)) |
| | **SD card** | ZX Evolution and ZX Spectrum Next: the card in use (for the Next, see [The SD card](zx-next.md#the-sd-card)). The other machines that take an SD card board: the board, one at a time - **None**, **divMMC** (48K, 128K, +2, +2A, +3, the Pentagons) or **Z-Controller** (the Pentagons, the Scorpions and the ZXM-Phoenix, see [Z-Controller](sd-hdd.md#z-controller)). The divMMC's RAM, EEPROM jumper and firmware are in its window (see [divMMC](divmmc.md)); while it is on, the row reads **SD card (!)** and the floppy and hard disk controllers are out of the machine |
| | **Cartridge** | 48K and ALF only: the cartridge in use |
| **Input** | **Joystick** | **Joystick 1** while **Joystick 2** is shown: **None**, **Kempston 5-bit**, **Kempston 8-bit**, **Fuller (port 127)**; not 8-bit on the Scorpion ZS 256 and Turbo+; Fuller on the 48K, 128K, +2, +2A and +3 only; the ALF's cannot be changed (see [Joysticks](input.md#joysticks)) |
| | **Joystick 2** | shown while the first is a Kempston: **None**, **Kempston 5-bit (port 55)**, **Kempston 8-bit (port 55)**, **Fuller (port 127)** on the machines that take it; not on the Profi, ZXM-Phoenix and ALF |
| | **Mouse** | **None** or **Kempston mouse**; sensitivity and wheel in its window (see [Mouse](input.md#mouse)) |
| | **PC keyboard** | ATM Turbo 2+ and ZX Evolution only: which scan codes the machine gets (see [Machines with a keyboard of their own](input.md#machines-with-a-keyboard-of-their-own)) |
| **Sound** | **Board filter** | the **Sound** page's, the board's own - what it put between the beeper and your ears - or any filter, for this machine only (see [Board filter](#board-filter)) |
| | **PSG** | the AY/YM chips, from **None** to **x3 - ZX Next**, and **Fuller Box** on the 48K; chip, clock and stereo in its window (see [PSG](#psg)) |
| | **DAC** | **None**, **Covox only**, **Soundrive 1.05 mode 1** or **mode 2** |
| | **General Sound** | **None**, **Original** or **NeoGS** (see [General Sound](#general-sound)); its ROM in its window |
| | **SAA1099** | **Off** or **On** |
| **Board features** | **Turbo** | the turbo steps: **x1 (no turbo)**, **x1, x2** or **x1, x2, x4** |
| | **Clock** | Pentagon, Pentagon 1024 SL and ZXM-Phoenix only: **None** or **Gluk**, the clock chip Gluk Reset Service shows (see [The Gluk clock](#the-gluk-clock)); on the Pentagon 1024 SL and the ZXM-Phoenix it is part of the board |
| | **ZiFi** | ZX Evolution (TSConf) only: **Not connected**, or **ESP-01 (emulated)** - the Wi-Fi module on the board's ZiFi ports (see [ZiFi](machines.md#zifi)). **Server on the network** in its window is the setting the **ESP UART** row has |
| | **ESP UART** | ZX Spectrum Next only: **Not connected**, **ESP-01 (emulated)** - the Wi-Fi module with Espressif's AT firmware 1.7.6, on this computer's network - or a serial port of this computer with a real module on it. In its window, **Server on the network** lets other computers reach a server the module opens, and a UDP link's own port; off, only this computer reaches the server, at 127.0.0.1, and a UDP link hears only whom it sent to. On, Windows asks once whether to let Xpeccy+ through its firewall |
| | **Pi UART** | ZX Spectrum Next only: a serial port of this computer for the Pi's UART |
| | **Shadow RAM** | Robik only: the 16 KB under the ROM and how it is switched in - **Off**, or **Port #0F (Robik)**: any IN or OUT on port 15 swaps it with the ROM (see [Robik](machines.md#robik)); grayed with 128 KB |
| | **BRIGHT** | Robik only: **All bright**, the factory board, or **Two levels**, BRIGHT wired by the owners' jumper |
| | **Cell edges** | Robik only: **Off** or **On**, the thin line where a character cell's colors change |

Changes take effect when you press **Apply** or {icon}`ok-apply` **OK**.

## On the ZX Spectrum Next

```{index} ZX Spectrum Next; Options, NextZXOS settings
```

![The Machine page on the ZX Spectrum Next](images/options-machine-next.png)

The ZX Spectrum Next sets up most of its hardware itself. NextZXOS sets it at start, from
its own settings, and a program may change it as it runs. So on the Next, the page shows
groups of its own in place of the usual ones, under a **ZX Spectrum Next** heading with the
version of its core. What NextZXOS has set is grayed out. You set the rest here, as on the
other machines.

| Group | What it shows |
|---|---|
| **Storage** | **SD card**, the card's path (it is put in from the **Media** menu, see [The SD card](zx-next.md#the-sd-card)); **NextZXOS**, the version the machine runs; **Tape** with its settings (see [Machine: Tape](#machine-tape)) |
| **Input** | **Joystick**, the left and the right one; **Mouse**, its DPI and buttons, with a {icon}`settings` gear for the mouse's **Sensitivity** and **Swap buttons** - its check box is this computer's mouse in use, a click in the window then takes the pointer; **Keyboard**, issue 2 or 3 |
| **Sound** | **PSG**: the chip, **x3** with TurboSound on (all three play) or **x1**, and the stereo; **AY mono** for each chip; **DAC**: Covox; **Beeper**: where BEEP goes, and the internal speaker |
| **Board features** | **Timing**: the CPU speed, 50 or 60 Hz, and the timings; **Contention**, **Timex RD** and **ULAplus**; **ESP UART** and **Pi UART** |

The values are what the machine has set now. Hold the mouse over one to see what else it
can be. To change them, press NMI in NextZXOS, then choose **Settings**. A change made there
takes effect when the menu closes. **Next (+3)** in **Timings** is the timing that NextZXOS
calls **Next**, the timing of the +3. **Scanlines** and **HDMI Sound** are not listed: they
are for a monitor, and they are not emulated. **Advanced settings** is grayed out on the
Next.

## Overclock

```{index} Overclock slider, Overclock, Overclock Up, Overclock Down
```

**Overclock** on the **Machine** page of **Options** is a slider for the CPU's clock:
**No overclock**, then **Overclock x2**, **x4** and **x8**. The CPU runs faster, while the
frame rate stays the same. To slow the whole machine down or speed it up, frames and
sound included, use **Slow Motion** and **Fast Forward** (see [Speed and time](time.md)).

No real machine ran faster than 14 MHz, so above that speed a program's timing is not
guaranteed. The slider's position is not saved: the next time you start Xpeccy+, there
is no overclock. The **Overclock Up** and **Overclock Down** hotkeys move the slider too.

## Advanced settings

```{index} Machine: Advanced Settings, Base clock, Raster layout, Floating bus, Contended memory, contention, ULA snow, ULA plus
```

{icon}`settings` **Advanced settings**, the first button in the right-hand column of the
page, opens **Machine: Advanced Settings**. It holds the settings of the hardware itself, not
of how you use it. Leave them alone unless you know the hardware.

- **CPU** - **Base clock**, the frequency of the crystal the board runs on. The frame rate
  is derived from it too.
- **ULA** - **Raster layout** (the size of the frame and where the interrupt falls in it),
  **ULA pattern**, **Floating bus**, **Ear input**, and check boxes for **Contended memory**,
  **Contended I/O**, **Early timings**, **4T border**, **ULA snow...**,
  **...and it crashes**, **MIC in the beeper** and **ULA plus**.
- **Board** - **Even M1** (Scorpion ZS 256) and **DD palette** (Profi).

Each one is explained beside it, or in a tooltip when you hold the mouse over it. On the
ZX Spectrum Next the button is grayed out, because the Next sets these itself (see
[On the ZX Spectrum Next](#on-the-zx-spectrum-next)).
[Contention, snow and the floating bus](ula-snow-floating-bus.md) explains what these
are and how they are emulated.

## Machine: Tape

```{index} tape; settings, Machine: Tape
```

On the **Machine** page of **Options**, the **Storage** group has a **Tape** row. It sums
up the settings: it shows **plain**, or the settings that are on: **fast**, **flash**,
**edge**, **auto**. By default all four are on. The {icon}`settings` button at the end of the
row opens the **Machine: Tape** sheet:

- **Playback speed**;
- **Auto play / stop**;
- **Rewind at end**, and under it **Next tape of a set**: when a tape of a set ends, the
  next tape of the set starts (on by default). If this is off, the tape starts over;
- **Fast loading**, **Flash loading** and **Edge detection**.

**Playback speed**, **Auto play / stop**, **Rewind at end**, **Next tape of a set**
({icon}`tape-autorev` **Autoreverse** there) and **Fast loading** are also in the
**Tape Player**, where a change takes effect at once.

You set the tape's loudness with **Tape** in the **Volumes** group of the **Sound** page
(see [Sound page](options-sound.md)).

## Machine: Floppy Disk

```{index} Machine: Floppy Disk, Interleave, Number of drives, TR-DOS ROM
```

The {icon}`settings` gear in the **Floppy disk** row of the **Machine** page opens
**Machine: Floppy Disk**:

![Machine: Floppy Disk](images/options-machine-floppy.png)

- **Fast disk access** - no waiting for the drive or the disk system; see
  [Fast Disk Access](disks.md#fast-disk-access).
- **TR-DOS ROM** - which ROM image the Beta Disk runs.
- **Interleave** - the order of sectors on each track of a `.trd` or `.scl` image, set when
  the image is opened. TR-DOS formats its own disks as 1, 9, 2, 10...
- **Disk with no boot file** - what starts on a TR-DOS disk that has no `boot`; see
  [The boot file](disks.md#the-boot-file).
- **Number of drives** - from one (A) to four (A to D). A +3 has two at most. A drive left
  out is not there at all, and programs find it missing.
- **Drives** - for each drive, **80 cylinders**, **Double side** and **Sound**: how it
  sounds with Drive Sound on, a 5.25" or a 3.5" drive, bare or in a case (see
  [Drive sound](options-sound.md#drive-sound)).

## Sound devices

```{index} sound devices
```

The **Sound** group on the **Machine** page of **Options** lists the sound devices of
the running machine. Each machine keeps its own devices, so a change here applies to this
machine only. The button with the {icon}`settings` gear at the end of a row opens the
device's further settings. You set how loud each device plays on the
[Sound page](options-sound.md).

### Board filter

```{index} Board filter; of a machine
```

The beeper is a single bit of a port, but what you heard from it depended on the board: a
48K's own small speaker, a TV, an amplifier behind a coupling capacitor. On some machines
the sound chip went the same way. In the **Board filter** list you pick what this machine is
heard through:

- **Global setting**, the default - the **Board filter** of the **Sound** page, shown in
  gray: **Global setting (No filter)**, or, with **By machine** there,
  **Global setting (Machine spec)**, which is its board's own filter. The line under the
  list shows what this machine is heard through: **Result: TV (RF) (machine spec)**.
- below a separator line, **No filter**, and below one more line, the filters themselves.
  The board's own filter is marked: **TV (RF) (Machine spec)** on the 128K,
  **No filter (Machine spec)** on the Pentagon.

Every choice except the first is this machine's own, and you hear it whatever the **Sound**
page says. The marked filter filters what the board filtered. Any other filter takes all of
the sound. The mouse wheel does not change the list while it is closed. A filter you pick
under the **Mute** button's arrow or in **Sound** of the right-click menu is for every
machine, this one too: the machine's own choice is dropped, and the list goes back to
**Global setting**. [Board filter](options-sound.md#board-filter) describes the filters,
and [A machine's own](options-sound.md#a-machines-own) explains how the **Sound** page
shows the machines with a choice of their own.

### PSG

```{index} PSG, AY, YM, TurboSound, TurboSound FM
```

```{index} see: sound chip; PSG
```

The PSG is the sound chip most music on the Spectrum is written for. The **PSG** row sets
how many of them the machine has:

| Choice | What you get |
|---|---|
| **None** | no sound chip |
| **x1 - AY/YM** | one chip, three voices - the 128K machines and most clones |
| **Fuller Box** | on the 48K only: the sound chip of the Fuller Box, a 1983 interface, for games that play through it |
| **x2 - TurboSound** | two chips, six voices, for music written for TurboSound |
| **x2 - TurboSound FM** | two YM2203 chips: TurboSound with FM synthesis, for music written for TurboSound FM |
| **x3 - ZX Next** | three chips, nine voices |

A program written for one chip plays on the first chip of two or three, and sounds the
same.

```{index} Fuller Box
```

The **Fuller Box** has its AY on ports of its own, 63 and 95. Programs written for the 128K's sound
chip are silent with it unless they know the Box too: for those, pick **x1 - AY/YM**. When you
pick **Fuller Box**, the **Fuller** joystick is switched on as well, as **Joystick** or, beside a
Kempston, as **Joystick 2**; a Kempston on port 55 stays. If you do not want the joystick, change it
back before you press **OK** or **Apply**.

```{index} Machine: PSG, AY-3-8910, YM2149, YM2203, PSG; clock, PSG; stereo
```

The {icon}`settings` gear opens **Machine: PSG**:

![Machine: PSG](images/options-machine-psg.png)


- **Chip** - **AY-3-8910** or **YM2149**. The two sound alike, but the YM2149 plays volume
  envelopes in finer steps. **YM2203** is the chip of TurboSound FM. Choosing
  **x2 - TurboSound FM** sets it, and then the list is grayed out. With **Fuller Box** it
  is always the AY-3-8910.
- **Clock** - the chip's clock in MHz, which sets the pitch. **Auto** is half the
  machine's base CPU clock, as the boards divide it, or the Fuller Box's own **1.63819**, and
  the list shows the resulting value. **1.773447** is the clock of the ZX Spectrum 128, +2 and
  +3, and **1.75** is the clock of most clones. Music written for one of them sounds a little
  out of tune on the other. You can also type a clock of your own.
- **Stereo** - the order of the three voices from left to right for this machine. The
  first choice, the default, is the **PSG stereo** of the **Sound** page -
  **Global setting (ABC)**, or, with **By machine** there,
  **Global setting (Machine spec)**, which is how this board sends the voices out. The line
  under the list shows what you hear: **Result: Mono (machine spec)**. If you choose
  **Mono** or an order, it is this machine's own, whatever the **Sound** page says. The
  board's own order is marked: **Mono (Machine spec)** on the 128K, **ABC (Machine spec)**
  on the Pentagon (see [A machine's own](options-sound.md#a-machines-own)). You set how far
  apart the sides are with **Separation** on the **Sound** page, for every machine.

### DAC

```{index} DAC, Covox, Soundrive
```

A DAC plays digitized sound - speech, drums and samples - written to a port byte by
byte:

- **None** - no DAC;
- **Covox only** - one mono channel on port #FB;
- **Soundrive 1.05 mode 1** - four channels, two on each side, on ports #0F, #1F (left)
  and #4F, #5F (right);
- **Soundrive 1.05 mode 2** - the same four channels on ports #F1, #F3 (left) and #F9,
  #FB (right).

Pick the one the program is written for.

### General Sound

```{index} General Sound, NeoGS
```

General Sound is a sound card with a processor and memory of its own, which plays music
modules and samples for the programs written for it. You set how far apart its two sides
are with **Separation** on the **Sound** page. The row puts one in the machine:

- **Original** - the card as X-Trade made it. When a channel's volume changes, it clicks,
  as on the card, and each side carries some of the other;
- **NeoGS** - the card NedoPC makes today: up to 8 channels, 4 MB of memory, no clicks,
  and its own firmware. Programs written for the NeoGS find it, and those that use its
  ZX-DMA can read and write the card's memory directly. Its SD card slot and MP3
  chip are not there yet. The ZX Evolution machines come with one.

The {icon}`settings` gear opens **Machine: General Sound**:

- **ROM** - the card's own ROM: the Original's ROM of this machine, or the NeoGS flash
  image, which every machine shares. Another NeoGS image starts the card afresh. Pick it
  from the list, or from a file with the {icon}`fileopen` folder button;
- **Reset** - the card is reset together with the machine.

### SAA1099

```{index} SAA1099
```

A sound chip with six voices, found on some sound cards for the Spectrum. **On** puts it
in the machine.

## The Gluk clock

```{index} Gluk clock, clock chip; Gluk, Gluk Reset Service; clock chip
```

The Gluk clock is a clock chip that Pentagon owners added to their boards, made for Gluk
Reset Service, the service ROM of the Pentagons. The Pentagon 1024 SL has it on the board.
On the Pentagon, set **Clock** to **Gluk** to fit it. Gluk then shows the time and date in
its menu. If you reset to **Service** with **S** held down, Gluk opens its CMOS Setup. The
time comes from your computer. Gluk keeps its own settings in the chip, such as the drive
and the turbo (see [Turbo Mode](machines.md#turbo-mode)).

The ZXM-Phoenix has a clock on the same ports, kept by the controller of its keyboard and
mouse. Programs that read the Gluk clock read this one.

## Your own machines

```{index} machine; your own, Save machine, Restore machine, Delete this machine, machines folder
```

A change you make to a machine stays with that machine. It is saved when you apply it and
when you switch to another machine, so when you come back to that machine, you find it as
you left it. Each machine keeps its own settings: memory, the ROM set and the marked ROM,
base clock, turbo steps, the **Advanced settings**, and its devices - disk interface and
number of drives, hard disk interface, PSG, DAC, General Sound, SAA1099, clock, joystick,
mouse and PC keyboard. The other settings on the page, such as the tape settings, are the
same for every machine.

A built-in machine you have changed gets an asterisk after its name. It still gets the
fixes that a new version of Xpeccy+ brings, in every setting you did not change.

The three buttons on the **Machine** page:

- {icon}`save-as` **Save machine...** saves the current settings as a new machine under a
  name you give (Xpeccy+ suggests the machine's name with `(mine)` after it). The new
  machine appears in the machine list and runs at once. It is based on the machine it was
  made from, so it too gets that machine's fixes in every setting you did not change. No
  other machine may have the same name.
- {icon}`refresh` **Restore machine** undoes every change. A built-in machine goes back to
  its original settings. One of your own goes back to the settings of the machine it was
  made from, and stays in the list.
- {icon}`cancel` **Delete this machine** removes a machine of your own, after asking, and
  switches to the one it was made from. You cannot delete a built-in machine: use
  **Restore machine** instead.

Each machine you have changed or made is a small text file in the `machines` folder of the
settings folder (see [Where the settings are](getting-started.md#where-the-settings-are)).
It holds only what differs from the machine it is based on. If you delete the file of a
built-in machine while Xpeccy+ is closed, it does the same as **Restore machine**.
{icon}`save-as` **Export settings...** on the **Application** page exports your own
machines together with the settings.

## ROM images

```{index} ROM image, roms folder, Machine: ROM, Font
```

The ROM images are in the `roms` folder of the settings folder. Xpeccy+ comes with every
image its machines need. The images come under their own license terms. `LICENSE` and
`PROVENANCE.md` in the same folder say where each one came from.

To replace a ROM for every machine that uses it, put your file into `roms` under the same
name. On Linux and macOS a new version of Xpeccy+ adds the images it is missing but never
overwrites one that is already there, so your file stays.

To give one machine a different ROM, click the {icon}`settings` **ROM** button on the
**Machine** page. The **Machine: ROM** window lists the machine's ROM banks, named after
what is in each, such as **ROM 0 (Basic 128)**:

- pick a file from the list, which holds every `.rom` and `.bin` file in the `roms` folder;
- or click the {icon}`fileopen` folder button beside it to pick a file from any folder;
- mark the bank a plain reset starts from (**Boots from the marked ROM**).

**Font** is the text-mode font, for the machines that have one. The General Sound ROM is in
the **Machine: General Sound** window, and the TR-DOS ROM in **Machine: Floppy Disk**.

```{index} Expert settings, Machine: ROM Files, Romset Editor
```

{icon}`settings` **Expert settings** opens **Machine: ROM Files**, the same ROM set shown
file by file: where each part starts in its file, how much of it is read, and where it is
placed in the machine's ROM. Its buttons {icon}`add` add a file, {icon}`edit` edit or
{icon}`cancel` remove the one selected, and {icon}`lamp` fill the set with the machine's
standard ROMs again. Adding or editing opens the **Romset Editor** with **File**,
**File offset**, **Size** (0 reads to the end of the file) and **ROM pos**, all in KB.

The new ROM is in place when you press **Apply**. Reset the machine to start from it.

If a ROM file cannot be read - moved, deleted or on a disk that is not there - Xpeccy+ tells
you which file it is, and the machine runs with that bank empty.
