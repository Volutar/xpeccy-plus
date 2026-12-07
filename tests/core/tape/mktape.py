#!/usr/bin/env python3
"""Write the tape bench's images into a folder: test.tap, test.tzx, test.pzx (test.tap
as PZX), test2.pzx (every PZX block type), test3.pzx (a DATA of no pulses before a
pilot), and for each of them a .bytes file listing the bytes every data block carries,
in order, which the bench checks the decoded blocks against.

  mktape.py <folder>
"""

import struct
import sys
from pathlib import Path


def fnv(data):
    h = 2166136261
    for c in data:
        h = ((h ^ c) * 16777619) & 0xffffffff
    return h


def tap_body(flag, data):
    """A block as a loader sees it: flag, data, xor checksum."""
    b = bytes([flag]) + data
    x = 0
    for c in b:
        x ^= c
    return b + bytes([x])


def header(kind, name, length, par1, par2):
    return bytes([kind]) + name.ljust(10).encode("ascii") + struct.pack("<HHH", length, par1, par2)


def pattern(n, seed):
    return bytes((i * seed + (i >> 3)) & 0xff for i in range(n))


def write_tap(path, blocks):
    with open(path, "wb") as f:
        for b in blocks:
            f.write(struct.pack("<H", len(b)) + b)


def tzx_block(bid, payload):
    return bytes([bid]) + payload


def pzx_block(tag, payload):
    return tag.encode("ascii") + struct.pack("<I", len(payload)) + payload


def pzx_puls(*words):
    """PULS from its words as stored: a count word has bit 15 set and is over #8000."""
    return pzx_block("PULS", struct.pack("<%dH" % len(words), *words))


def pzx_data(data, level, tail, s0, s1, bits=None):
    bits = len(data) * 8 if bits is None else bits
    head = struct.pack("<IHBB", bits | (level << 31), tail, len(s0), len(s1))
    return pzx_block("DATA", head + struct.pack("<%dH" % len(s0), *s0) + struct.pack("<%dH" % len(s1), *s1) + data)


def pzx_paus(ticks, level):
    return pzx_block("PAUS", struct.pack("<I", ticks | (level << 31)))


def pzx_head(major, minor, *strings):
    return pzx_block("PZXT", bytes([major, minor]) + b"\0".join(s.encode("utf-8") for s in strings))


def pzx_rom(body):
    """A block as the rom saves it: pilot low first, syncs high and low, bits high first."""
    pilot = 8063 if body[0] < 0x80 else 3223
    return (pzx_puls(0x8000 + pilot, 2168, 667, 735)
            + pzx_data(body, 1, 945, (855, 855), (1710, 1710)))


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)

    code = pattern(256, 7)
    tap = [
        tap_body(0x00, header(3, "quicktest", len(code), 32768, 32768)),
        tap_body(0xff, code),
        tap_body(0xff, pattern(100, 13)),		# headerless
    ]
    write_tap(out / "test.tap", tap)

    std_hdr = tap_body(0x00, header(3, "tzxtest", 64, 40000, 32768))
    std_data = tap_body(0xff, pattern(64, 3))
    turbo = tap_body(0xff, pattern(64, 5))
    looped = tap_body(0xff, pattern(24, 9))
    last = tap_body(0xff, pattern(32, 17))
    pure = pattern(16, 11)
    blocks = [
        tzx_block(0x30, bytes([21]) + b"xpeccy-plus tape test"),
        tzx_block(0x10, struct.pack("<HH", 1000, len(std_hdr)) + std_hdr),
        tzx_block(0x10, struct.pack("<HH", 1000, len(std_data)) + std_data),
        # turbo: pilot, sync1, sync2, zero, one, pilot count, used bits, pause, length
        tzx_block(0x11, struct.pack("<HHHHHHBH", 2000, 600, 700, 500, 1000, 1500, 8, 500)
                  + struct.pack("<I", len(turbo))[:3] + turbo),
        # a pilot and syncs of its own for the pure data after them: one block whose
        # bytes are the #14's
        tzx_block(0x12, struct.pack("<HH", 1500, 200)),
        tzx_block(0x13, bytes([3]) + struct.pack("<HHH", 800, 900, 1000)),
        tzx_block(0x14, struct.pack("<HHBH", 600, 1200, 8, 1000) + struct.pack("<I", len(pure))[:3] + pure),
        tzx_block(0x21, bytes([4]) + b"loop"),
        tzx_block(0x24, struct.pack("<H", 2)),
        tzx_block(0x10, struct.pack("<HH", 300, len(looped)) + looped),
        tzx_block(0x25, b""),
        tzx_block(0x22, b""),
        tzx_block(0x2a, struct.pack("<I", 0)),
        tzx_block(0x10, struct.pack("<HH", 1000, len(last)) + last),
    ]
    with open(out / "test.tzx", "wb") as f:
        f.write(b"ZXTape!\x1a" + bytes([1, 20]))
        for b in blocks:
            f.write(b)

    # test.tap as the rom would have saved it, a second of silence after each block
    with open(out / "test.pzx", "wb") as f:
        f.write(pzx_head(1, 0))
        for b in tap:
            f.write(pzx_rom(b) + pzx_paus(3500000, 0))

    # every block type
    p_hdr = tap_body(0x00, header(0, "pzxtest", 40, 10, 40))
    p_prog = tap_body(0xff, pattern(40, 19))
    # labels in UTF-8: Cyrillic "side", and a 2-byte character across the 63 bytes a label holds
    side = "turbo " + "".join(chr(c) for c in (0x441, 0x442, 0x43e, 0x440, 0x43e, 0x43d, 0x430))
    long_text = "x" * 62 + chr(0x416) + "tail"
    blocks = [
        pzx_head(1, 0, "pzx bench", "Author", "nobody"),
        pzx_block("BRWS", side.encode("utf-8")),
        # a turbo block, data starting low: a repeat count, then single pulses
        pzx_puls(0x8000 + 1500, 2000, 600, 700),
        pzx_data(turbo, 0, 945, (500, 500), (1000, 1000)),
        pzx_paus(1750000, 1),
        pzx_block("STOP", struct.pack("<H", 1)),
        pzx_block("BRWS", long_text.encode("utf-8")),
        # pulses only: a zero pulse turns the level (high), three turn it once, two
        # never; 74565 T and 40000 T need the long form, with a count before them
        pzx_puls(0, 3000, 0x8003, 0, 3000, 0x8002, 0, 3000, 0x8001, 0x8001, 0x2345, 0x8001, 0x8000, 0x9C40),
        # direct-recording style bits: not a data block
        pzx_data(bytes([0xA5, 0x3C]), 0, 0, (855, 0), (0, 855)),
        pzx_paus(3500000, 0),
        pzx_block("xpcy", b"own"),			# a custom block, passed over
        pzx_block("STOP", struct.pack("<H", 0)),
        # a second file put after the first: header and data with no pause between,
        # the header with no tail
        pzx_head(1, 0, "second part"),
        pzx_puls(0x8000 + 8063, 2168, 667, 735),
        pzx_data(p_hdr, 1, 0, (855, 855), (1710, 1710)),
        pzx_rom(p_prog),
        pzx_paus(700000, 0),
        # a part of another major version ends the reading
        pzx_head(2, 0, "future"),
        pzx_rom(p_prog),
    ]
    with open(out / "test2.pzx", "wb") as f:
        for b in blocks:
            f.write(b)

    # a DATA with no pulses (no bits, no tail) after a pause: the pilot after it still
    # leads into the data block that follows
    p_lone = tap_body(0xff, pattern(20, 23))
    with open(out / "test3.pzx", "wb") as f:
        f.write(pzx_head(1, 0) + pzx_paus(350000, 0)
                + pzx_data(b"", 0, 0, (855, 855), (1710, 1710), bits=0)
                + pzx_rom(p_lone) + pzx_paus(350000, 0))

    for name, datas in (("test.tap", tap), ("test.tzx", [std_hdr, std_data, turbo, pure, looped, looped, last]),
                        ("test.pzx", tap), ("test2.pzx", [turbo, p_hdr, p_prog]), ("test3.pzx", [p_lone])):
        lines = [f"{len(d)} {fnv(d):08X}" for d in datas]
        (out / (name + ".bytes")).write_text("\n".join(lines) + "\n", encoding="ascii")
    return 0


if __name__ == "__main__":
    sys.exit(main())
