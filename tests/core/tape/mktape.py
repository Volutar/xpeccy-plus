#!/usr/bin/env python3
"""Write the tape bench's images into a folder: test.tap, test.tzx, test.pzx (test.tap
as PZX), test2.pzx (every PZX block type), test3.pzx (a DATA of no pulses before a
pilot), num.tzx (what an .szx's tape number counts: texts, stops, pauses), call.tzx
(a call and a jump: blocks played out of the file's order), call2.tzx (a block open over
the call), and for each of them a .bytes file listing the bytes every data block
carries, in order, which the bench checks the decoded blocks against. long15.tzx, long18.tzx,
most18.tzx, long19.tzx and long.wav hold one level for longer than one signal may, flow-*.tzx play
out of the file's order: where another's .szx puts the tape. bounds/ holds what
mkbounds.py writes: images no reader may take long over.

  mktape.py <folder>
"""

import struct
import sys
from pathlib import Path

import mkbounds
from tapefmt import TZX_HEAD, l3, pzx_block, pzx_head, tzx_block, w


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
            f.write(w(len(b)) + b)


def tzx_std(pause, data):
    return tzx_block(0x10, struct.pack("<HH", pause, len(data)) + data)


def tzx_pure(zero, one, pause, data):
    return tzx_block(0x14, struct.pack("<HHBH", zero, one, 8, pause) + l3(len(data)) + data)


def write_tzx(path, blocks):
    with open(path, "wb") as f:
        f.write(TZX_HEAD + b"".join(blocks))


def pzx_puls(*words):
    """PULS from its words as stored: a count word has bit 15 set and is over #8000."""
    return pzx_block("PULS", struct.pack("<%dH" % len(words), *words))


def pzx_data(data, level, tail, s0, s1, bits=None):
    bits = len(data) * 8 if bits is None else bits
    head = struct.pack("<IHBB", bits | (level << 31), tail, len(s0), len(s1))
    return pzx_block("DATA", head + struct.pack("<%dH" % len(s0), *s0) + struct.pack("<%dH" % len(s1), *s1) + data)


def pzx_paus(ticks, level):
    return pzx_block("PAUS", struct.pack("<I", ticks | (level << 31)))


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
        tzx_std(1000, std_hdr),
        tzx_std(1000, std_data),
        # turbo: pilot, sync1, sync2, zero, one, pilot count, used bits, pause, length
        tzx_block(0x11, struct.pack("<HHHHHHBH", 2000, 600, 700, 500, 1000, 1500, 8, 500)
                  + struct.pack("<I", len(turbo))[:3] + turbo),
        # a pilot and syncs of its own for the pure data after them: one block whose
        # bytes are the #14's
        tzx_block(0x12, struct.pack("<HH", 1500, 200)),
        tzx_block(0x13, bytes([3]) + struct.pack("<HHH", 800, 900, 1000)),
        tzx_pure(600, 1200, 1000, pure),
        tzx_block(0x21, bytes([4]) + b"loop"),
        tzx_block(0x24, struct.pack("<H", 2)),
        tzx_std(300, looped),
        tzx_block(0x25, b""),
        tzx_block(0x22, b""),
        tzx_block(0x2a, struct.pack("<I", 0)),
        tzx_std(1000, last),
    ]
    write_tzx(out / "test.tzx", blocks)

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

    # what an .szx's tape number counts: every TZX block. Ours are 3, 4, 8-9, 10-12 (closed by
    # #13's pause) and 15; a number on 13 or 14 gives 15, on 16 the tape run out
    n_hdr = tap_body(0x00, header(3, "numbers", 16, 32768, 32768))
    n_data = tap_body(0xff, pattern(16, 29))
    n_more = tap_body(0xff, pattern(8, 31))
    n_last = tap_body(0xff, pattern(12, 37))
    info = bytes([1, 0, 7]) + b"numbers"
    blocks = [
        tzx_block(0x30, bytes([4]) + b"text"),					# 0
        tzx_block(0x32, struct.pack("<H", len(info)) + info),			# 1
        tzx_block(0x21, bytes([1]) + b"A"),					# 2
        tzx_std(1000, n_hdr),		# 3
        tzx_std(1000, n_data),	# 4
        tzx_block(0x22, b""),							# 5
        tzx_block(0x20, struct.pack("<H", 0)),					# 6 stop
        tzx_block(0x30, bytes([1]) + b"B"),					# 7
        tzx_block(0x20, struct.pack("<H", 500)),				# 8 a pause, nothing pending
        tzx_std(1000, n_more),	# 9
        tzx_block(0x12, struct.pack("<HH", 1500, 300)),			# 10
        tzx_block(0x13, bytes([2]) + struct.pack("<HH", 600, 700)),		# 11
        tzx_pure(600, 1200, 0, n_data),	# 12
        tzx_block(0x20, struct.pack("<H", 700)),				# 13 closes 10-12
        tzx_block(0x20, struct.pack("<H", 0)),					# 14 stop
        tzx_std(1000, n_last),	# 15
        tzx_block(0x30, bytes([3]) + b"end"),					# 16
    ]
    write_tzx(out / "num.tzx", blocks)

    # played A (0), B (4) by the call at 1, C (2), then the jump at 3 to the end
    c_a = tap_body(0xff, pattern(10, 41))
    c_b = tap_body(0xff, pattern(11, 43))
    c_c = tap_body(0xff, pattern(12, 47))
    blocks = [
        tzx_std(1000, c_a),		# 0
        tzx_block(0x26, struct.pack("<Hh", 1, 3)),				# 1 call 4
        tzx_std(1000, c_c),		# 2
        tzx_block(0x23, struct.pack("<h", 3)),					# 3 jump to 6, the end
        tzx_std(1000, c_b),		# 4
        tzx_block(0x27, b""),							# 5 return
    ]
    write_tzx(out / "call.tzx", blocks)
    # a pilot tone (0) whose data (4) the call plays: one block of ours, C (2) another
    blocks[0] = tzx_block(0x12, struct.pack("<HH", 2168, 3223))
    blocks[4] = tzx_pure(855, 1710, 1000, c_b)
    write_tzx(out / "call2.tzx", blocks)

    # n: a block with bytes, by its number; the rest play the tape on from elsewhere
    def flow(name, *parts):
        write_tzx(out / f"flow-{name}.tzx", [tzx_std(1000, tap_body(0xff, bytes([i]))) if p == "data" else p for i, p in enumerate(parts)])

    def jump(n):
        return tzx_block(0x23, struct.pack("<h", n))

    def call(*n):
        return tzx_block(0x26, struct.pack("<H%dh" % len(n), len(n), *n))

    ret = tzx_block(0x27, b"")
    text = tzx_block(0x30, bytes([1]) + b"t")
    loop = tzx_block(0x24, struct.pack("<H", 3))
    # 0, 4, 2, 6: the jumps at 1, 5 and 3
    flow("jumps", "data", jump(3), "data", jump(3), "data", jump(-3), "data")
    # 0, 4, 6, 2, 8: a call of two, a return from each, a jump over them
    flow("calls", "data", call(3, 5), "data", jump(5), "data", ret, "data", ret, "data")
    flow("loop", "data", loop, text, "data", tzx_block(0x25, b""), "data")
    # a call in a call is passed over, a jump taken a second time ends the tape
    flow("nested", "data", call(2), "data", call(-1), "data", ret, "data")
    flow("again", "data", jump(1), "data", jump(-2), "data")
    # a text and a stop ahead of a jump, then one past the end; 5 is never reached
    flow("past", "data", text, tzx_block(0x20, struct.pack("<H", 0)), jump(3), "data", "data", "data", jump(100))
    # a tone, a jump out of the middle of it, and a pause that ends it there
    tone = tzx_block(0x12, struct.pack("<HH", 2168, 300))
    flow("tone", tone, jump(2), "data", tone, jump(1), tzx_block(0x20, struct.pack("<H", 500)), "data")

    # a level held for 700 s between shorter ones, more ticks than an int counts: bits of 65535 T,
    # samples (their number's top bit set), symbols with no edge
    bits = "01" + "0" * 3 + "1" * 37400 + "0" + "1"
    bits += "0" * (-len(bits) % 8)
    raw = int(bits, 2).to_bytes(len(bits) // 8, "big")
    write_tzx(out / "long15.tzx", [tzx_block(0x15, struct.pack("<HHB", 65535, 1000, 8) + l3(len(raw)) + raw)])
    csw = bytes([200, 100, 0]) + struct.pack("<I", 0x92000000) + bytes([50, 60])
    body = w(1000) + l3(3500000) + bytes([1]) + struct.pack("<I", 5) + csw
    write_tzx(out / "long18.tzx", [tzx_block(0x18, struct.pack("<I", len(body)) + body)])
    # the longest a #18 can ask for, at one sample a second: cut at 2^32 - 1 ticks
    body = w(1000) + l3(1) + bytes([1]) + struct.pack("<I", 1) + bytes([0]) + b"\xff" * 4
    write_tzx(out / "most18.tzx", [tzx_block(0x18, struct.pack("<I", len(body)) + body)])
    # silences of 400 and 700 s between runs of 40 pulses, 4 samples each at 4000 Hz
    run = (b"\xe0" * 4 + b"\x20" * 4) * 20
    pcm = run + b"\x80" * 1600000 + run + b"\x80" * 2800000 + run
    head = b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 4000, 4000, 1, 8) + b"data" + struct.pack("<I", len(pcm))
    (out / "long.wav").write_bytes(b"RIFF" + struct.pack("<I", len(head) + len(pcm)) + head + pcm)
    # the pulse goes on in the second #19 too, which no pause parts from the first
    blocks = []
    for syms in (((0, 1), (1, 20000)), ((1, 17400), (0, 2))):		# 0: an edge, 1: none
        body = struct.pack("<HIBBIBB", 0, len(syms), 1, 2, 0, 0, 0)
        body += struct.pack("<BHBH", 0, 5000, 1, 65535) + b"".join(struct.pack("<BH", *s) for s in syms)
        blocks.append(tzx_block(0x19, struct.pack("<I", len(body)) + body))
    write_tzx(out / "long19.tzx", blocks)

    for name, datas in (("test.tap", tap), ("test.tzx", [std_hdr, std_data, turbo, pure, looped, looped, last]),
                        ("test.pzx", tap), ("test2.pzx", [turbo, p_hdr, p_prog]), ("test3.pzx", [p_lone]),
                        ("num.tzx", [n_hdr, n_data, n_more, n_data, n_last]), ("call.tzx", [c_a, c_b, c_c]),
                        ("call2.tzx", [c_b, c_c])):
        lines = [f"{len(d)} {fnv(d):08X}" for d in datas]
        (out / (name + ".bytes")).write_text("\n".join(lines) + "\n", encoding="ascii")
    mkbounds.write(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
