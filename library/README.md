# Online library

`zxdb.txt.gz` is the list of programs that File > Online Library searches. It is a database
derived from [ZXDB](https://github.com/zxdb/ZXDB), the database behind
[Spectrum Computing](https://spectrumcomputing.co.uk), and like ZXDB it is made available under the
[Open Database License (ODbL) 1.0](https://opendatacommons.org/licenses/odbl/1-0/). Any rights in
individual contents of the database belong to their owners. The MIT license of Xpeccy+ does not
cover this file.

It is gzip-compressed text. `tools/zxdb_index.py` in the
[Xpeccy+ sources](https://github.com/dotkoval/xpeccy-plus) makes it from the ZXDB dump and
describes its format. A newer list is made every week, if ZXDB has changed, and published as the
[library](https://github.com/dotkoval/xpeccy-plus/releases/tag/library) release, where Xpeccy+
gets it from. The line that starts with `V` says which day's dump it was made from.

The list has names, years, authors, file addresses and links to maps only. It has no programs
or pictures in it: Xpeccy+ downloads a file from Spectrum Computing when you open it, and a
program's screens when it is selected, unless you turn the screens off. Programs whose
owners do not allow downloads are not in the list.

## zxart.txt.gz

`zxart.txt.gz` is the list of programs on [ZXArt](https://zxart.ee), the library's other source, used
with the permission of the site's owner. It has titles, years, groups, publishers, types and
the order by rating, no programs or pictures. Any rights in them belong to their owners, and the MIT
license of Xpeccy+ does not cover this file.

Xpeccy+ makes it: **Download again** in the Online Library, with ZXArt picked, writes `zxart.txt.gz`
to the settings folder. Before a release, that file is copied here right after the download, before
Xpeccy+ adds any news to it: `zxart-check` refuses a list with news.

## images.txt.gz

`images.txt.gz` tells which game a tape, a disk or a snapshot is, by the start of its SHA-1. Xpeccy+
uses it to offer cheats for the game you open. It has no cheats in it. `tools/zxdb_images.py` makes
it from the database of [ZX Pokemaster](https://github.com/ladyeklipse/ZX-Pokemaster), which is under
the MIT license:

> Copyright (c) 2021 Elia Iliashenko
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
> associated documentation files (the "Software"), to deal in the Software without restriction,
> including without limitation the rights to use, copy, modify, merge, publish, distribute,
> sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or
> substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
> NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
> NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
> DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
> OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
