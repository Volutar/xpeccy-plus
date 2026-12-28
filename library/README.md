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
program's loading screen when it is selected, unless you turn the screens off. Programs whose
owners do not allow downloads are not in the list.
