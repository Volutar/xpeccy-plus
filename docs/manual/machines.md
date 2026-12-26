# Machine menu

```{index} machine
```

```{index} see: profile; machine
```

In the **Machine** menu you pick the machine and control it: **Model**, **Reset**, **NMI**,
**Turbo Mode**, then **Pause**, **Fast Mode**, **Slow Motion**, **Fast Forward**,
**Allow Rewind**, and **Mute**. You set up each machine on the
[Machine page](options-machine.md) of **Options**.

Xpeccy+ comes with the Sinclair and Amstrad models of the ZX Spectrum, the ZX Spectrum Next,
the best-known clones and the ZX Evolution board. Each one is a complete machine: memory,
ROM images, disk interface, sound and timing are already set as on the real hardware.

## The built-in machines

```{index} machine; built-in, ZX Spectrum 48K, ZX Spectrum 128K, ZX Spectrum +2, ZX Spectrum +2A, ZX Spectrum +3, ZX Spectrum Next, ZX Spectrum Next KS3, Pentagon, Pentagon 1024 SL, Scorpion ZS 256, Scorpion ZS 256 Turbo+, ATM Turbo 2+, Profi v3, Profi v5, ZXM-Phoenix, ZX Evolution, ZX Evolution; BaseConf, ZX Evolution; TSConf, BaseConf, TSConf, ALF TV Game, ALF TV Game 128K, Robik
```

The machine list shows them in this order, in five groups.

| Machine | Memory | Disk | Notes |
|---|---|---|---|
| **ZX Spectrum 48K** | 48 KB | - | Sinclair's 48K; beeper only; cartridge slot |
| **ZX Spectrum 128K** | 128 KB | - | Sinclair's 128K; AY |
| **ZX Spectrum +2** | 128 KB | - | Amstrad's first model, the gray +2: the 128K with its own ROMs and late ULA timing; AY |
| **ZX Spectrum +2A** | 128 KB | - | Amstrad's later model: Amstrad gate array, four +3 ROMs; AY |
| **ZX Spectrum +3** | 128 KB | +3, two drives | the +2A with a 3-inch disk drive; AY |
| **ZX Spectrum Next** | 1024 or 2048 KB | - | the first Kickstarter's board and the N-Go: Z80N up to 28 MHz, three AYs and DACs, divMMC and SD card, Wi-Fi; see [ZX Spectrum Next](zx-next.md) |
| **ZX Spectrum Next KS3** | 4096 KB | - | the third Kickstarter's board with core 3.03: faster at 28 MHz, zxnDDMA; see [The two models](zx-next.md#the-two-models) |
| **Pentagon** | 128 KB | Beta Disk | YM, Covox; Kempston mouse and joystick |
| **Pentagon 1024 SL** | 1024 KB | Beta Disk | as the Pentagon; turbo x2, Gluk clock; starts Gluk Reset Service |
| **Scorpion ZS 256** | 256 KB | Beta Disk | AY, Covox; Kempston mouse and joystick |
| **Scorpion ZS 256 Turbo+** | 256 KB | Beta Disk | the Scorpion with the Turbo+ board: SMUC hard disk, turbo x2, ProfROM 4.44 |
| **Robik** | 48 or 128 KB | - | a 48K clone of plain logic chips from Cherkasy: beeper on a piezo, Kempston joystick; Cyrillic ROM, 11 keys of its own, shadow RAM; see [Robik](#robik) |
| **ATM Turbo 2+** | 1024 KB | Beta Disk | YM, Covox; ATM hard disk, Kempston mouse and joystick, turbo x2 |
| **Profi v3** | 512 KB | Beta Disk | version 3 board; AY, Covox; Kempston mouse and joystick, turbo x2 |
| **Profi v5** | 1024 KB | Beta Disk | version 5 board; YM, Covox; Profi hard disk, DD palette, Kempston mouse and joystick, turbo x2 |
| **ZXM-Phoenix** | 2048 KB | Beta Disk | the board of revision 08.1 with the ROM made for revision 07: two YM (TurboSound); NemoIDE hard disk, SD card, clock, Kempston mouse with wheel and joystick, turbo x2 by a switch; see [ZXM-Phoenix](#zxm-phoenix) |
| **ZX Evolution (BaseConf)** | 4096 KB | Beta Disk | the ZX Evolution board running BaseConf: two YM (TurboSound), Covox; NemoIDE hard disk, SD card, PC keyboard, mouse with wheel, turbo x2 and x4 |
| **ZX Evolution (TSConf)** | 4096 KB | Beta Disk | the same board running TSConf; as BaseConf, and Wi-Fi (see [ZiFi](#zifi)) |
| **ALF TV Game** | 48 KB | - | a games console built on the 48K: no AY; cartridges, two joysticks |
| **ALF TV Game 128K** | 128 KB | - | the 128K version of the console; YM |

```{index} Beta Disk, TR-DOS
```

**Beta Disk** is the TR-DOS disk interface. The **+3** has its own drives and +3DOS (see
[Floppy disks](disks.md)).

On the clones and the +3 the disk interface is part of the board, and so are the hard disk
interfaces of the ATM Turbo 2+, the Profi v5 and the ZX Evolution. Options shows them, but
does not let you remove them.

A name with an asterisk after it in the list, such as `Pentagon *`, is a built-in machine
you have changed (see [Your own machines](options-machine.md#your-own-machines)).

## Model

```{index} machine; choosing, Model
```

Pick a machine in any of these places:

- **Machine > Model** on the menu bar;
- the {icon}`model-zx48` **Model** button on the toolbar;
- **Model** in the right-click menu over the picture;
- the machine's name in the status bar, with either mouse button;
- **Model** on the **Machine** page of **Options**, then **Apply**.

![Machine > Model](images/menu-machine.png)

When you switch machines, the new machine is reset, and its name is shown over the picture
and in the status bar. The tape and the disks stay in, and the tape is rewound to its
start. An RZX recording stops, and the rewind history starts over.

In **Options**, pick the machine first and change its settings after that. If **Apply**
switches the machine, what you changed on the **Machine** page is dropped, since it was for
the old machine. Changes on the other pages are applied to the new one. The page then
shows the new machine's settings.

Opening a file can also switch the machine, if the current one cannot run it. See
[Run a program](getting-started.md#run-a-program).

## Reset

```{index} Reset, Reset; ROM to start from
```

Click **Machine > Reset** to reset the machine. Its menu lists the ROMs a reset can start
the machine from, such as **Basic 128**, **Basic 48**, **Service** and **TR-DOS**. The one
in bold is the ROM a plain reset starts from, and the reset key is shown beside it.
**TR-DOS** is there only if the machine has a Beta Disk interface. On macOS, a click on
**Reset** only opens the menu, and the bold item there is the plain reset.

![Machine > Reset on a Pentagon](images/menu-reset.png)

On the ATM Turbo 2+, the ZX Evolution, the ZX Spectrum Next and the ALF consoles the list
holds only **Soft Reset**: these machines start their own firmware on every reset.

The Pentagon 1024 SL starts from **Service**, Gluk Reset Service, as the board does. Gluk
checks which keys are held down as it starts: hold **S** and reset for its CMOS Setup, or
**F** for its help. To get the same on the Pentagon, set the plain reset to **Service**.

When the [divMMC](divmmc.md) is on, a plain reset starts **Basic 128** instead, on both
machines. Gluk and the divMMC cannot work together. The divMMC switches its own memory in
whenever the processor runs code at certain addresses at the start of the ROM, and Gluk runs
code at two of them (#0008 and #0038) as it starts. esxDOS then takes over in the middle of
Gluk, and the machine hangs. **Service** in the list still starts Gluk, with this result.

A click on the {icon}`shutdown` **Reset** button on the toolbar resets the machine, and the
arrow beside it opens the list. **Reset** in the right-click menu works the same way. F12
resets in both hotkey presets.

To change the ROM a plain reset starts from, click the {icon}`settings` **ROM** button on
the **Machine** page of **Options** and mark another ROM (see
[ROM images](options-machine.md#rom-images)).

```{index} Hard Reset, power off and on
```

**Hard Reset**, at the end of the list, switches the machine off and on again. Nothing of
what ran before is left. The RAM comes up as the real machine's does at power-on (cleared
if the machine's power-on pattern is not known). A [divMMC](divmmc.md) and a General Sound
card also start as at power-on, while a reset leaves them as they are. A program that
keeps its state across a reset, as the Scorpion's service monitor does, starts afresh. The
CMOS memory, an EEPROM and the media keep what they hold. Switching to another machine is a
power-on too.

```{index} Reset to 48K, Reset to 128K, Reset to DOS, Reset to Service
```

The **Hotkeys** page of **Options** also has **Reset to 48K**, **Reset to 128K**,
**Reset to DOS**, **Reset to Service** and **Hard Reset**, with no keys set at first.
On a machine that cannot start from that ROM, the key only shows a short message.

## NMI

```{index} NMI
```

{icon}`grp-nmi` **NMI** on the toolbar, or **Machine > NMI**, sends a non-maskable
interrupt to the CPU. What happens then depends on the machine's ROM. It does nothing while
an RZX recording plays. The key is F10 in the Classic preset and Shift+F10 in the Modern
one. When a [divMMC](divmmc.md) is on, it is the board's NMI button. On the ZX Spectrum Next
it is the yellow NMI button on its side (see [ZX Spectrum Next](zx-next.md)).

The button stays down as long as you hold its key, and for at least three frames after a
click. On the machines with a Beta Disk interface (the Scorpion, the Pentagon and the other
clones) it is the "magic" button. As on the real board, the NMI comes only when the program
runs in RAM: it works from 128 BASIC or a game, but never from 48 BASIC or the TR-DOS
prompt. If you hold the button down, the NMI comes again each time the program gets back
into RAM.

## Turbo Mode

```{index} Turbo Mode, turbo, Switch Turbo
```

**Machine > Turbo Mode** lists the turbo steps the machine's board has, with the CPU clock
each one gives, for example **x2 (7 MHz)**. It is grayed out on a machine with no turbo, and
while an RZX recording plays. The **Switch Turbo** hotkey steps through the list.

A board that has a turbo usually lets programs switch the turbo too. Then a program can
change the step you picked, and Xpeccy+ shows the new clock over the picture.

On the Pentagon 1024 SL, Gluk Reset Service runs its own menu at 7 MHz and sets the turbo
again every time it reads its clock, so you cannot switch the turbo while the menu is on the
screen. The programs it starts run at the speed you pick with its **W** key: **Fast**
(7 MHz) or **Slow** (3.5 MHz), shown at the top of its menu. Gluk keeps the choice in the
clock chip, and a new machine starts with **Slow**.

On the ZXM-Phoenix the turbo is a switch on the case, which no program can reach, and
**Turbo Mode** is that switch. The board drops to 3.5 MHz by itself while TR-DOS works and
goes back to 7 MHz after it.

The **Overclock** slider of the **Machine** page of **Options** runs the CPU faster still,
on any machine; see [Overclock](options-machine.md#overclock).

## ZXM-Phoenix

```{index} ZXM-Phoenix, Fatall, TR-DOS 6.11Q
```

The ZXM-Phoenix is a clone built of plain logic chips, made by Mick (Mick Laboratory) since
2009. It has the memory of a KAY and of a Scorpion, up to 2048 KB, and a frame of its own,
312 lines of 224 ticks. Its border changes color only every eight pixels, so border
pictures made for a Pentagon look different on it, as they do on the real board. Programs
written for the Phoenix draw their border pictures right only here.

The machine is the board of revision 08.1, and it starts the ROM made for revision 07. This
ROM has a menu with **Fatall 0.25** by savelij (a file manager for the SD card and the hard
disk), TR-DOS 6.11Q, whose drive D is a RAM disk, and both BASICs. On the board are a Beta
Disk interface, a NemoIDE hard disk interface, an SD card slot, a clock on the
[Gluk clock](options-machine.md#the-gluk-clock)'s ports, two YM chips as TurboSound, a
Kempston mouse and a Kempston joystick.

In the **Memory** list of the [Machine page](options-machine.md), **1024 KB** is the board
with one memory module and **128 KB** the board with its 128 KB jumper closed, for programs
that set the memory ports carelessly. The older ROM of these boards, BIOS 5.03, is
`phoenix.rom` in the ROM folder: pick it as the machine's ROM to run it.

## ZiFi

```{index} ZiFi, ZX Evolution; Wi-Fi, TSConf; Wi-Fi, Wi-Fi; ZX Evolution
```

ZiFi is the ZX Evolution's Wi-Fi under TSConf: an ESP-01 module on the board's controller,
which a program reaches through the ports `#xxEF`. The **ZiFi** row on the **Machine** page of
**Options** fits it (**ESP-01 (emulated)**) or leaves it out (**Not connected**, the
default; see [Machine page](options-machine.md)). The row is shown only for the
ZX Evolution (TSConf), because BaseConf does not have these ports.

![The Machine page on the ZX Evolution (TSConf), the module on ZiFi](images/options-machine-zifi.png)

The module is the same one the ZX Spectrum Next has (see
[Wi-Fi and serial ports](zx-next.md#wi-fi-and-serial-ports)). It answers as Espressif's AT
firmware 1.7.6 does. The connections a program opens go out through this computer's
network, and the module joins an access point of any name with any password. Its settings
are kept apart from those of the Next's module, in `nvram/esp01-zifi.conf` of the settings
folder. **Server on the network**, in the row's window, is one setting shared by both.

The ZiFi client by HackerVBI (`zifi.spg`) takes the network name and the password from
`zifi.ini` on the SD card. ESP probe 2 takes them from the file `wifipass` on its disk.

Not emulated: the board's RS-232 connector, which shares these ports (what is sent to it
goes nowhere), and ZiFi32, the newer board with an ESP32.

## Robik

```{index} Robik, shadow RAM; Robik, BRIGHT; Robik, cell edges; Robik
```

The Robik is a ZX Spectrum 48K built of plain logic chips by NPO Rotor in Cherkasy. Its ROM,
version V03, is the 48K's BASIC with Cyrillic letters and a keyboard of 64 keys. It starts
in white on blue with "© "SELTO-ROTOR" Computer V03". Its frame is its own, 313 lines of 212
ticks. Nothing in it is contended except a write to the screen's memory, #4000-#5FFF, which
waits from 1 to 4 ticks. The timings were measured on the boards of three owners.

Three things differ from board to board, and the **Board features** group of the
[Machine page](options-machine.md) of **Options** has a row for each:

- **Shadow RAM**: 16 KB of RAM under the ROM. Any OUT or IN on port 15 swaps the ROM and
  this RAM, and a write to the ROM's addresses always goes into the RAM, so a ROM loaded
  into memory can be copied there and switched in. The owners did this with the 48K's ROM,
  for programs that the Robik's own ROM does not run. A reset brings the ROM back, and the
  RAM keeps its bytes until the power goes off. The default is **Port #0F (Robik)**; **Off**
  is for a board without it.
- **BRIGHT**: the factory board does not wire BRIGHT, so every color is bright, the border's
  too (**All bright**, the default). **Two levels** is the owners' jumper: bright and normal,
  as on a 48K.
- **Cell edges**: most boards show a thin line, half a pixel wide, where a character cell's
  colors differ from the one before it: the pixels of the new cell are drawn for a moment in
  the old colors. On by default.

Owners upgraded some boards to 128 KB, and added an AY and a Kempston mouse. **128 KB** in the
**Memory** list is such a board. Port #7FFD pages memory as on a Pentagon 128, and the ROMs
are the Pentagon 128's, in its order: ROM 0 is its menu with a TR-DOS item (**Basic 128**),
ROM 1 is 48K BASIC, ROM 2 the service ROM, and ROM 3 TR-DOS. The upgrade replaced the
Robik's own ROM, so that ROM is in ROM 4 and runs only at 48 KB. The frame, the clock and the
wait stay the Robik's. A write into either screen, page 5 or page 7, waits wherever the page
is paged in. It is not known how such a board switched its shadow RAM, so it has none, and
**Shadow RAM** is grayed out. If you change **Memory** between 48 and 128 KB, the machine is
switched off and on again, as if the other board were fitted, and it boots that board's ROM:
the menu at 128 KB, the Robik's BASIC at 48 KB (another ROM can be chosen in
**Machine: ROM**). You pick the AY and the mouse on the same page, at any memory size.

The keymap **Robik**, which the Robik uses by itself (see [Keymaps](input.md#keymaps)), puts
the Robik's 11 keys of its own (Х, Ж, Э, Б, Ю, comma, period, EDIT, DELETE and the language
keys C and L) on the PC keys at their places on the Robik's case: Tab is EDIT, Backspace is
DELETE, `-` the period, `/` the comma, `[` Х, `;` Ж, `'` Э, `,` Б, `.` Ю, Right Alt C and
Right Ctrl L. On a Mac, C is the right Command, tapped alone, and L is the right Option.

It is not yet known whether the piezo also sounds the tape output.

## Pause, Fast Mode, Slow Motion, Fast Forward, Allow Rewind

These change how fast the machine runs, and let it go back in time; see
[Speed and time](time.md).

## Mute

```{index} Mute, volume
```

{icon}`speaker` **Mute** on the toolbar, or **Machine > Mute**, silences the sound and
brings it back. The arrow beside the **Mute** button opens a slider for the volume, the
**Board filter**'s choices and the **Output filters**, **Low cut** and **High cut** (see
[Toolbar](toolbar.md) and [Board filter](options-sound.md#board-filter)). **Sound** in the
right-click menu has **Mute** and the same filters.

Turn the mouse wheel over the picture with Alt held to turn the volume up or down by 5%
(**Volume Up** and **Volume Down** in [Hotkeys](hotkeys.md#mouse), where they can have keys
too). The slider under the **Mute** button shows the new volume for a moment. If the
toolbar is hidden, the volume is shown over the picture. While the mouse is grabbed, the
wheel goes to the machine instead.

This volume is the same as **Master** on the **Sound** page, and both mute and volume
are kept for the next start.

```{toctree}
:maxdepth: 2

zx-next
time
```
