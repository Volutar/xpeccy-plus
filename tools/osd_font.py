# Cut the letters over the picture out of Terminus Font's bold BDFs (OFL) into atlases.
# usage: python tools/osd_font.py <terminus-font-4.49.1 folder> res/osd
# writes font-<px>.png (white letters on clear, 32 cells a row) and font.txt (their code points, the
# same order for every size); needs Pillow. The same input gives the same bytes.
import os
import sys
from PIL import Image

# keep in step with osdSizes and osdCols in src/osdfont.cpp and the files in xpeccy.qrc
SIZES = [14, 16, 18, 20, 22, 24, 28, 32]
COLS = 32

# ASCII, Latin-1, Latin Extended-A, basic Greek, Cyrillic with the Ukrainian U+0490, U+0491, and the signs
WANTED = (list(range(0x20, 0x7F)) + list(range(0xA0, 0x180)) + list(range(0x391, 0x3CA))
          + list(range(0x400, 0x460)) + [0x490, 0x491]
          + [0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2022, 0x2026, 0x2030,
             0x2039, 0x203A, 0x20AC, 0x2116, 0x2122, 0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x2195,
             0x2212, 0x25B2, 0x25B6, 0x25BC, 0x25C0])


def load_bdf(path):
    glyphs = {}
    ascent = 0
    with open(path, encoding="latin-1") as f:
        lines = f.read().splitlines()
    i = 0
    cp = None
    while i < len(lines):
        word = lines[i].split(" ", 1)[0]
        args = lines[i].split()[1:]
        if word == "FONT_ASCENT":
            ascent = int(args[0])
        elif word == "FONTBOUNDINGBOX":
            cell = (int(args[0]), int(args[1]))
        elif word == "ENCODING":
            cp = int(args[0])
        elif word == "BBX":
            bw, bh, bx, by = map(int, args)
        elif word == "BITMAP":
            rows = []
            for _ in range(bh):
                i += 1
                v = int(lines[i], 16)
                nb = len(lines[i]) * 4
                rows.append([(v >> (nb - 1 - x)) & 1 for x in range(bw)])
            glyphs[cp] = (bx, ascent - (by + bh), rows)
        i += 1
    return cell, glyphs


def main():
    src, out = sys.argv[1], sys.argv[2]
    fonts = {s: load_bdf(os.path.join(src, "ter-u%db.bdf" % s)) for s in SIZES}
    cps = [c for c in WANTED if all(c in g for _, g in fonts.values())]
    os.makedirs(out, exist_ok=True)
    rows = (len(cps) + COLS - 1) // COLS
    for s, ((cw, ch), glyphs) in fonts.items():
        img = Image.new("LA", (COLS * cw, rows * ch), (255, 0))
        for n, c in enumerate(cps):
            bx, top, bits = glyphs[c]
            x0, y0 = (n % COLS) * cw + bx, (n // COLS) * ch + top
            for y, r in enumerate(bits):
                for x, v in enumerate(r):
                    if v:
                        img.putpixel((x0 + x, y0 + y), (255, 255))
        img.save(os.path.join(out, "font-%d.png" % s), optimize=True)
    with open(os.path.join(out, "font.txt"), "w", newline="\n") as f:
        f.write("# code points of the cells of font-<px>.png, %d a row; cut by tools/osd_font.py from\n" % COLS)
        f.write("# Terminus Font 4.49.1 bold, (C) 2020 Dimitar Toshkov Zhekov, OFL 1.1 (LICENSE_TERMINUS)\n")
        for r in range(rows):
            f.write(" ".join("%04X" % c for c in cps[r * COLS:(r + 1) * COLS]) + "\n")
    print("%d glyphs, sizes %s" % (len(cps), SIZES))


if __name__ == "__main__":
    main()
