# Letters over the picture

The messages, FPS, HALT counter, CPU clock and rewind seconds drawn over the picture
(`src/osdfont.cpp`).

- `font-<px>.png` - the letters, white on clear, 32 cells a row: one atlas a pixel size, 14 at
  100 % and the others for the larger screen scales (18 at 125 %, 22 at 150 %, 24 at 175 %, 28 at 200 %,
  whole multiples past 32).
- `font.txt` - the code points of the cells, in the same order in every atlas: ASCII, Latin-1,
  Latin Extended-A, Greek, Cyrillic with Ukrainian, dashes, quotes, arrows. A letter not there is
  drawn from DejaVu Sans Mono in the same cell.

Made by `tools/osd_font.py` from the bold BDFs of Terminus Font 4.49.1 by Dimitar Toshkov
Zhekov; under the SIL Open Font License 1.1 - see LICENSE_TERMINUS.
