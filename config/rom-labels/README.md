# ROM labels

Names for the routines of known ROMs, the ranges in them that are data, and the system
variables of their systems, shown by the Debugger where the user has no label or mark of
their own. Switch them off in Options - Debugger - **ROM labels** and **System variables**.
The lists are the `.labels` files in this folder, read by the program when it starts; none
is built into it. This file says where they come from.

A ROM is known by its bytes: each list names the MD5 of every 16K bank it fits, so a ROM file
with the same bytes gets the names wherever it comes from, and a changed one does not. A list
also fits the patched copies of its ROM in the clones (the 48 BASIC of the 128K, +2, +3,
Pentagon, Scorpion, Profi, ATM and ZX Evo; the 128 editor of the Pentagon, Scorpion and the
others), whose code sits at the same places; a name or a data range whose bytes were changed on
such a ROM is left out there. The +2 ROM 0 has a list of its own: the 128K ROM 0's names moved
to the same code of the +2, found by Paul Farrow's disassemblies of the two.

Every name is in the namespace of its system - `BASIC48`, `BASIC128`, `P3ROM0`, `P3ROM1`,
`P3DOS`, `TRDOS` - as `BASIC48.LD_BYTES`; the short name works too where no other system in
the machine and no label of the user's has it.

Like the ROM images, **these lists are not all covered by the MIT license of Xpeccy+** - each
one keeps the terms of its own source, listed below.

## The format

The Debugger's text format, described in `docs/debugger-format.md` of the sources. A list
uses these lines of it:

```
rom BASIC48 <MD5> [skip X...]       a 16K bank the list fits. skip: what it does not have.
                                    X is a name, or the offset (or a range of offsets)
                                    where a data, num or adr record starts
BASIC48:0556 BASIC48.LD_BYTES       a name: the ROM's name and the offset in it, the full name
db BASIC48:3D00 768                 data: db, dw, da (words that are addresses), dm (text),
dc BASIC48:0095 368                 dc (text whose strings end with bit 7); the length in
                                    bytes or words, N*K for K statements of N
num BASIC48:0347                    the word in the instruction there is a number
adr BASIC48:0C10                    ... is an address
05:5C3A BASIC48.ERR_NR 1            a system variable: RAM bank 5 at its CPU address, the size
```

A list's ROM name only ties its names to its `rom` lines; the namespace is the first part of
each name. A system variable is there while a ROM with names of its namespace is. Where a
source gives each statement of data a line of its own (Richard Dymond's and Paul Farrow's
`DEFB`, `DEFW`, `DEFM` lines), the list's data is cut into those statements, so the Debugger
shows a table row by row as the disassembly does; a string ending with bit 7 stays one `dc`.

A word of data is `da` if it is an address in the same ROM or in RAM. Any other word is `dw`. That
includes an address in another ROM, such as the word after `RST #28`: this ROM's name for that
address would be wrong.

For the word in `LD rr,nn` the Debugger has a rule: if the ROM has a name for the value, one from
#0100 up shows that name and a lower one stays a number. `num` and `adr` mark the instructions where the rule is wrong.

The list's source says what a word is. Richard Dymond marks the numbers. Paul Farrow writes an
address as `L0048` and a number as `$0048`. Klive IDE's and Marcos Cruz's files do not mark it, so
for their lists it comes from Klive's comments and from the code.

## 48K BASIC - Richard Dymond, CC BY-SA 3.0

`48.labels` in this folder: 1097 names and 234 data ranges from "The Complete Spectrum ROM
Disassembly" by Richard Dymond (<https://github.com/skoolkid/rom>, `sources/rom.skool`, commit
efb80489, 2026-11-06), (c) 2026 Richard Dymond, whose routine names follow the book of that
name by Dr Ian Logan and Dr Frank O'Hara (Melbourne House, 1983). Used under the **Creative
Commons Attribution-ShareAlike 3.0 Unported License**
(<https://creativecommons.org/licenses/by-sa/3.0/>), as he allowed for his part of it (e-mail
of 2026-11-10); his comments, which hold the book's annotations, are not taken. It is a
separate data file, read by the program at run time and not built into it, so the program
itself stays under the MIT license. Changed for Xpeccy+ on 2026-11-10: `val` renamed
`val_fn`, since `VAL` is one of the pseudo-variables of the Debugger's expressions; data
ranges from his `DEFB`, `DEFS` (both shown as bytes), `DEFM` (text) and `DEFW` (addresses)
lines; the system variables left out (`sysvars-basic48.labels` has them, from the manual).
Changed on 2027-01-02: the words he marks as numbers are `dw`, and `num` and `adr` records are
added.

## 128K, +2A/+3 - Klive IDE, MIT

The names of `basic128.labels` (128K ROM 0, 1085 names) and `basic128-plus2.labels` (+2 ROM
0, 1070 of them, placed by Paul Farrow's disassemblies, below); the names and data ranges of
`p3rom0-40/41`, `p3rom1-40/41` (+2A/+3 ROM 0 and ROM 1, v4.0 and v4.1), `p3dos-40/41` (ROM 2,
with the jump table below), and `basic48-spp3-40-3`, `basic48-spp3-41-3` (the 48 BASIC of the
+2A/+3 where it differs from the 48K's); the names of `basic48-sp128-1` (the 128K's) that Paul
Farrow's file does not give. From the ROM annotations of Klive IDE by Istvan Novak
(<https://github.com/Dotneteer/kliveide>, `src/public/roms`, commit e227b87c, 2026-11-06),
written from the ROM bytes and the manuals, under the **MIT license**:

```
MIT License

Copyright (c) 2021 草鞋没号

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

Added for Xpeccy+: the bytes after `RST #28` (an address in the other ROM) and after a call of
the error routine (a report code) marked as data, where the ROM's own code reads them. Changed on
2027-01-02 in the +2A/+3 lists of ROM 0, 1 and 2: numbers and addresses in another ROM are `dw`,
tables of addresses are `da`, and `num` and `adr` records are added.

## 128K and +2 - Paul Farrow, by his permission

The data ranges of `basic128.labels` (455) and `basic128-plus2.labels` (457), and where each
name of the 128K ROM 0 goes on the +2 ROM 0, from the ROM disassemblies of Paul Farrow
(<http://www.fruitcake.plus.com/Sinclair/Spectrum128/ROMDisassembly/>): "Spectrum 128 ROM 0
Disassembly" and "Spectrum +2 ROM 0 Disassembly", released 4 February 2019, which name as
contributors Matthew Wilson, who began the 128K ROM 0 one, Andrew Owen, Geoff Wearmouth, Rui
Tunes and Paul Farrow. In `basic48-sp128-1.labels`, the names and data ranges of the code the
128K added to its 48 BASIC (the keypad, the patches, the TV tuner test) from "Spectrum 128 ROM 1
Disassembly" (13 December 2011) by Geoff Wearmouth and Paul Farrow. Used with his permission:
"Sure, feel free. If it helps the debugger in your emulator then great!" (e-mail of
2026-11-13). His comments are not taken. Changed for Xpeccy+ on 2026-11-13: data ranges from
his `DEFB`, `DEFS` (bytes), `DEFW` (addresses) and `DEFM` (text) lines, a message's last
character (`'x'+$80`) and the (c) sign before one as part of its text; a hyphen in a ROM 1 name
written as an underscore. A name of the 128K goes to the line of his +2 disassembly that
matches the line of his 128K one it is on, or, for the few that match no line, where the +2
has the same bytes. Changed on 2027-01-02 in the two ROM 0 lists: the words he writes as numbers,
and the addresses in ROM 1, are `dw`, and `num` and `adr` records are added.

## +3DOS jump table - Xpeccy+

In `p3dos-40/41.labels`: the jump table at #0100 of the +2A/+3 ROM 2, 53 entries, under the
names the +3 manual gives the +3DOS and disk driver calls (`DOS_OPEN`, `DD_READ_SECTOR`...).
Written for this project, MIT license.

## TR-DOS - Marcos Cruz, by his permission

`trdos.labels` (the entry points at #3D00-#3D2F, every TR-DOS page), `trdos-503.labels`
(TR-DOS 5.03, 5.04T and the clones' pages with its code at the same places, 208 names, 113
data ranges), `trdos-prof39f-bank-3.labels` and `trdos-zxevo-fe-bank-9.labels` (builds whose
code moved, 200 names each), `sysvars-trdos.labels` (81 variables, #5CB6-#5D39). Names and
data ranges from "TR-DOS Disassembled" by Marcos Cruz (programandala.net, 2016-2017,
<https://github.com/programandala-net/tr-dos>, commit 3f58896b, 2023-10-31), used with his
permission: "you can use the labels and any other material from my TR-DOS 5.03
dissassembly in any way you need" (e-mail of 2026-11-08). Changed for Xpeccy+ on
2026-11-08: names in capitals with a dot written as an underscore (`cli_command.cat` as
`CLI_COMMAND_CAT`); `cli_command.gosub` renamed `CLI_COMMAND_LOAD`, the handler his own
table gives the LOAD token; `message.insert_destination_disk` moved from #2725 (inside an
instruction) to #2785, where that text is; the message, token and title blocks shown as
text; of the variables, the names of single bytes inside one (`filename.1`, `.high`) and the
fields of a disk sector in the buffer left out. On a build whose code moved, his names go
where it has the same code, and the functions and commands where its own tables point. Changed on
2027-01-02: two of his words after `RST #20` that are code (#1081, #19D2) left out, and the words
after `RST #20` in the code the clones add marked, the table at #288C cut into bytes and addresses
where the code moved, and `num` records added.

## System variables - Xpeccy+

Shown in operands and tips when the system's ROM is in the machine, written for this
project, MIT license: `sysvars-basic48.labels` (#5C00-#5CB5, the names of the ZX Spectrum BASIC
manual, chapter 25), `sysvars-basic128.labels` (#5B00-#5BFF, the ZX Spectrum +2 manual, chapter
8 part 25), `sysvars-p3rom0.labels` (#5B00-#5BFF of the +2A/+3, the +3 manual, chapter 8 part
25). TR-DOS's are Marcos Cruz's, above.
