#!/usr/bin/env python3
"""Images no reader may take long over or make much of: random TZX, PZX, TAP and WAV files
from a fixed seed (fuzz-*), and crafted ones that ask for more than a tape may take (c-*).
mktape.py writes them into <folder>/bounds with list.txt naming them in order, "full" after
those the bench reads at the real caps, "block" after those it reads at a small cap on a
block too (the rest at a smaller base, to be quick).

  mkbounds.py <folder>
"""

import random
import struct
import sys
import zlib
from pathlib import Path

from tapefmt import TZX_HEAD as HEAD, l3, pzx_block, pzx_head, tzx_block, w

FUZZ = 300  # files a format
PZX_HEAD = pzx_head(1, 0)


class Gen:
    def __init__(self, seed):
        self.rnd = random.Random(seed)

    def data(self, n):
        return self.rnd.randbytes(n)

    def tzx_block(self):
        r = self.rnd
        k = r.randrange(100)
        if k < 10:
            d = self.data(r.choice([0, 1, 2, 5, 19]))
            return bytes([0x10]) + w(r.choice([0, 0, 1, 50, 1000])) + w(len(d)) + d
        if k < 18:
            d = self.data(r.choice([0, 1, 2, 7]))
            return (bytes([0x11]) + struct.pack("<HHHHHHBH", 2000, 600, 700, 500, 1000, r.choice([0, 1, 2, 30]),
                    r.choice([0, 1, 7, 8, 9]), r.choice([0, 0, 5, 500])) + l3(len(d)) + d)
        if k < 30:
            return bytes([0x12]) + w(r.choice([0, 600, 2168])) + w(r.choice([0, 1, 2, 3, 40]))
        if k < 40:
            c = r.choice([0, 1, 2, 5])
            return bytes([0x13, c]) + b"".join(w(r.choice([0, 500, 700])) for _ in range(c))
        if k < 52:
            d = self.data(r.choice([0, 1, 2, 4]))
            return (bytes([0x14]) + struct.pack("<HHBH", 600, 1200, r.choice([0, 3, 8, 8, 8]),
                    r.choice([0, 0, 1, 50, 100, 101, 800])) + l3(len(d)) + d)
        if k < 57:
            d = self.data(r.choice([0, 1, 3]))
            return bytes([0x15]) + struct.pack("<HHB", 79, r.choice([0, 0, 10, 500]), r.choice([0, 1, 8])) + l3(len(d)) + d
        if k < 61:
            d = bytes(r.choice([0, 1, 5, 9]) for _ in range(r.choice([0, 1, 4, 9])))
            if r.randrange(3) == 0:
                d += b"\x00" + struct.pack("<I", r.choice([0, 100]))
            body = w(r.choice([0, 0, 500])) + l3(44100) + bytes([1]) + struct.pack("<I", len(d)) + d
            return bytes([0x18]) + struct.pack("<I", len(body)) + body
        if k < 69:
            npp = r.choice([1, 2])
            asp = r.choice([1, 2, 3])
            npd = r.choice([1, 2])
            asd = r.choice([2, 4])
            totp = r.choice([0, 1, 3])
            totd = r.choice([0, 1, 8, 17])
            body = b""
            if totp:
                for _ in range(asp):
                    body += bytes([r.randrange(4)]) + b"".join(w(r.choice([0, 400, 900])) for _ in range(npp))
                for _ in range(totp):
                    body += bytes([r.randrange(asp + (r.randrange(5) == 0))]) + w(r.choice([0, 1, 2, 9]))
            if totd:
                for _ in range(asd):
                    body += bytes([r.randrange(4)]) + b"".join(w(r.choice([0, 400, 900])) for _ in range(npd))
                nb = 1 if asd == 2 else 2
                body += self.data((totd * nb + 7) // 8)
            hd = w(r.choice([0, 0, 30, 400])) + struct.pack("<IBBIBB", totp, npp, asp, totd, npd, asd)
            return bytes([0x19]) + struct.pack("<I", len(hd) + len(body)) + hd + body
        if k < 79:
            return bytes([0x20]) + w(r.choice([0, 0, 1, 500, 2000]))
        if k < 82:
            return bytes([0x21, 1]) + b"g"
        if k < 84:
            return bytes([0x22])
        if k < 88:
            return bytes([0x2a]) + struct.pack("<I", 0)
        if k < 92:
            return bytes([0x2b]) + struct.pack("<IB", 1, r.randrange(2))
        if k < 95:
            return bytes([0x30, 2]) + b"tx"
        if k < 97:
            return bytes([0x32]) + w(3) + b"\x01\x00\x00"
        if k < 98:
            return bytes([0x35]) + b"0123456789abcdef" + struct.pack("<I", 2) + b"zz"
        return bytes([0x5a]) + b"XTape!\x1a\x01\x14"

    def tzx(self):
        r = self.rnd
        blocks = []
        for _ in range(r.randrange(1, 14)):
            k = r.randrange(20)
            if k == 0:
                blocks.append(bytes([0x24]) + w(r.choice([0, 1, 2, 3, 7])))
            elif k == 1:
                blocks.append(bytes([0x25]))
            elif k == 2:
                blocks.append(bytes([0x23]) + struct.pack("<h", r.choice([-3, -1, 0, 1, 2, 4])))
            elif k == 3:
                c = r.choice([0, 1, 2, 3])
                blocks.append(bytes([0x26]) + w(c) + b"".join(struct.pack("<h", r.choice([1, 2, 3, 5])) for _ in range(c)))
            elif k == 4:
                blocks.append(bytes([0x27]))
            else:
                blocks.append(self.tzx_block())
        f = HEAD + b"".join(blocks)
        if r.randrange(8) == 0:
            f = f[:r.randrange(10, len(f) + 1)]  # cut short, a flow block among the rest
        return f

    def pzx_block(self):
        r = self.rnd
        k = r.randrange(100)
        if k < 30:
            p = b""
            for _ in range(r.choice([0, 1, 2, 5])):
                c = r.choice([0, 1, 1, 2, 3, 20])
                ln = r.choice([0, 0, 500, 2168, 70000])
                if c != 1 or r.randrange(2):
                    p += w(0x8000 | c)
                p += (w(0x8000 | (ln >> 16)) + w(ln & 0xffff)) if ln >= 0x8000 else w(ln)
            return pzx_block("PULS", p)
        if k < 50:
            bits = r.choice([0, 1, 8, 16, 13])
            p0 = r.choice([0, 1, 2])
            p1 = r.choice([0, 1, 2])
            if r.randrange(2):
                p0 = p1 = 2
            s0 = [r.choice([0, 855])] * p0 if r.randrange(3) else [r.choice([0, 855, 900]) for _ in range(p0)]
            s1 = [1710] * p1 if r.randrange(3) else [r.choice([0, 1710, 1500]) for _ in range(p1)]
            p = struct.pack("<IHBB", bits | (r.randrange(2) << 31), r.choice([0, 945]), p0, p1)
            p += b"".join(w(x) for x in s0) + b"".join(w(x) for x in s1) + self.data((bits + 7) // 8)
            if r.randrange(10) == 0:
                p = p[:r.randrange(len(p) + 1)]
            return pzx_block("DATA", p)
        if k < 65:
            return pzx_block("PAUS", struct.pack("<I", r.choice([0, 0, 1, 3500000]) | (r.randrange(2) << 31)))
        if k < 72:
            return pzx_block("STOP", w(r.randrange(3)))
        if k < 78:
            return pzx_block("BRWS", b"label")
        if k < 84:
            return pzx_block("PZXT", r.choice([b"\x01\x00", b"\x01\x00Title\x00", b"\x01", b"", b"\x02\x00"]))
        return pzx_block(r.choice(["XXXX", "CSW\x00"]), self.data(r.choice([0, 3])))

    def pzx(self):
        r = self.rnd
        f = PZX_HEAD + b"".join(self.pzx_block() for _ in range(r.randrange(1, 16)))
        if r.randrange(12) == 0:
            f = f[:r.randrange(10, len(f) + 1)]
        return f

    def tap(self):
        r = self.rnd
        f = b""
        for _ in range(r.randrange(1, 12)):
            n = r.choice([0, 0, 1, 2, 3, 19, 100, 0xffff])
            f += w(n) + self.data(min(n, r.choice([n, 0, 5]), 4096))  # a long one cut short
        return f

    def wav(self):
        r = self.rnd
        k = r.randrange(6)
        if k == 0:  # square waves of random lengths, pilot-like among them
            s = []
            for _ in range(r.randrange(50, 1500)):
                s += [r.choice([30, 220])] * r.choice([1, 2, 10, 20, 27, 40])
            return wav(s)
        if k == 1:
            return wav(self.data(r.randrange(0, 20000)))
        if k == 2:  # header fields out of range
            return wav([128] * 100, rate=r.choice([0, 1, 4000, 192000, 1 << 30]),
                       bits=r.choice([0, 1, 8, 12, 16, 24, 32, 64]), chans=r.choice([0, 1, 2, 8, 9, 65535]),
                       fmt=r.choice([1, 3, 0xfffe, 2]))
        if k == 3:  # chunks before fmt, of sizes that run off or wrap
            ex = b""
            for _ in range(r.randrange(1, 5)):
                ex += b"LIST" + struct.pack("<I", r.choice([0, 1, 3, 100, 0xfffffff0, 0xffffffff])) + bytes(r.choice([0, 1, 4]))
            return wav([128, 0] * 50, extra=ex)
        if k == 4:
            f = wav([0, 255] * r.randrange(1, 500))
            return f[:r.randrange(0, len(f) + 1)]
        return wav([0, 255] * r.randrange(1, 5000), rate=r.choice([4000, 44100, 192000]))


def wav(samples, rate=44100, bits=8, chans=1, fmt=1, extra=b""):
    data = bytes(samples)
    fc = struct.pack("<HHIIHH", fmt, chans, rate, (rate * chans * bits // 8) & 0xffffffff, (chans * bits // 8) & 0xffff, bits)
    body = b"WAVE" + extra + b"fmt " + struct.pack("<I", 16) + fc + b"data" + struct.pack("<I", len(data)) + data
    return b"RIFF" + struct.pack("<I", len(body)) + body


def b19(totp, npp, asp, totd, npd, asd, body, pause=0, size=None):
    hd = w(pause) + struct.pack("<IBBIBB", totp, npp, asp, totd, npd, asd)
    return tzx_block(0x19, struct.pack("<I", len(hd) + len(body) if size is None else size) + hd + body)


def loop(block, n=65535):
    return bytes([0x24]) + w(n) + block + bytes([0x25])


def crafted():
    """name: (image, its mark in list.txt)"""
    b10 = bytes([0x10]) + w(0) + w(2) + b"\xff\x00"
    c = {}
    c["cut26.tzx"] = HEAD + b10 + bytes([0x26]) + w(3)  # its calls cut off
    c["pauseloop.tzx"] = HEAD + loop(bytes([0x20]) + w(1), 60000) * 4
    c["call0.tzx"] = HEAD + bytes([0x26]) + w(1) + struct.pack("<h", 0)
    c["callself.tzx"] = HEAD + bytes([0x26]) + w(0xffff) + struct.pack("<h", 0) * 0xffff
    c["loop10.tzx"] = HEAD + loop(b10)
    c["loop11.tzx"] = HEAD + loop(bytes([0x11]) + struct.pack("<HHHHHHBH", 2168, 667, 735, 855, 1710, 65535, 8, 0)
                                  + l3(2) + b"\xff\x00")
    c["loop12.tzx"] = HEAD + loop(bytes([0x12]) + w(600) + w(65535))
    # #19: a pilot symbol of 255 pulses, runs of 65535 of it
    c["sym19.tzx"] = HEAD + b19(2000, 255, 1, 0, 1, 2, bytes([0]) + w(1) * 255 + (bytes([0]) + w(65535)) * 2000)
    # #19: a symbol of no pulses, run 65535 times over and over
    c["idle19.tzx"] = HEAD + b19(20000, 1, 1, 0, 1, 2, bytes([0]) + w(0) + (bytes([0]) + w(65535)) * 20000)
    # #19: symbols that only make one pulse longer, then data a loader needs
    keep = b19(300, 1, 1, 0, 1, 2, bytes([2]) + w(100) + (bytes([0]) + w(65535)) * 300)
    data = b19(0, 1, 2, 8000, 1, 2, bytes([0]) + w(855) + bytes([0]) + w(1710) + b"\xa5" * 1000, pause=1000)
    c["keep19.tzx"] = HEAD + keep + data
    # #19: data symbols past the alphabet, pilot runs of a symbol past it: nothing made, all read
    c["skip19.tzx"] = HEAD + loop(b19(0, 1, 1, 0x7fffffff, 1, 3, (bytes([0]) + w(855)) * 3 + b"\xff" * 200)) * 8
    c["skip19p.tzx"] = HEAD + loop(b19(0x7fffffff, 1, 1, 0, 1, 2, bytes([0]) + w(855) + (bytes([5]) + w(65535)) * 100))
    # #19: lengths past the file, headers cut short
    c["len19.tzx"] = HEAD + b19(1, 1, 1, 0, 1, 2, bytes([0]) + w(855) + bytes([0]) + w(3), size=0x7fffffff)
    c["cut19.tzx"] = HEAD + b19(5, 255, 1, 0, 1, 2, b"", size=0x7fffffff)[:12]
    c["cut19d.tzx"] = HEAD + b19(0, 0, 1, 0xffffff01, 0x7f, 0, b"", size=100)[:17]
    # #18: 4M one-sample pulses deflated, the file padded to a size of its own
    z = zlib.compress(b"\x01" * (4 << 20), 1)
    body = w(0) + l3(44100) + bytes([2]) + struct.pack("<I", 0) + z
    csw = tzx_block(0x18, struct.pack("<I", len(body)) + body)
    pad = (32 << 10) - len(HEAD) - len(csw) - 21
    assert pad >= 0
    c["csw18.tzx"] = HEAD + tzx_block(0x35, b"padding".ljust(16) + struct.pack("<I", pad) + bytes(pad)) + csw
    # #18: a stream that does not inflate, a length past the file
    body = w(0) + l3(44100) + bytes([2]) + struct.pack("<I", 0) + b"\xff" * 4096
    c["bad18.tzx"] = HEAD + loop(tzx_block(0x18, struct.pack("<I", len(body)) + body)) * 8
    body = w(0) + l3(44100) + bytes([1]) + struct.pack("<I", 0) + b"\x05" * 4
    c["len18.tzx"] = HEAD + tzx_block(0x18, struct.pack("<I", 0x7fffffff) + body)
    d = b"\x55" * (256 << 10)
    c["rec15.tzx"] = HEAD + bytes([0x15]) + struct.pack("<HHB", 79, 0, 8) + l3(len(d)) + d
    # #15 of one level called from a loop: its bits read, one pulse made
    calls = bytes([0x26]) + w(1) + struct.pack("<h", 3)
    zero = bytes([0x15]) + struct.pack("<HHB", 1, 0, 8) + l3(4096) + bytes(4096)
    c["call15.tzx"] = HEAD + loop(calls) + bytes([0x20]) + w(0) + zero + bytes([0x27])
    # #11 of one byte and no pilot: no flag byte read
    c["one11.tzx"] = HEAD + bytes([0x11]) + struct.pack("<HHHHHHBH", 2168, 667, 735, 855, 1710, 3000, 8, 1000) + l3(1) + b"\xff"
    c["blocks.tzx"] = HEAD + loop(bytes([0x13, 1]) + w(600) + bytes([0x20]) + w(1))
    c["tab19.tzx"] = HEAD + b19(0, 0, 1, 1, 255, 1, b"\x00") + b10  # its table past the body, not the file
    c["cap12.tzx"] = HEAD + loop(bytes([0x12]) + w(600) + w(65535), 16)  # one block past its cap
    c["datapos.tzx"] = HEAD + loop(bytes([0x12]) + w(2168) + w(65535), 8) + b10  # data after pulses at the cap
    d = bytes(40 << 10)
    c["cut11.tzx"] = (HEAD + bytes([0x12]) + w(600) + w(1) + bytes([0x11]) + struct.pack("<HHHHHHBH", 2168, 667, 735, 855, 1710, 0, 8, 0)
                      + l3(len(d)) + d)  # data after a pulse, past a block's cap
    body = b"\xff" + bytes(999) + b"\xff"
    c["small.tap"] = (w(len(body)) + body) * 60  # small blocks past one block's cap
    c["callloop.tzx"] = HEAD + bytes([0x26]) + w(0xffff) + struct.pack("<h", 1) * 0xffff + loop(b10) + bytes([0x27])
    c["jumps.tzx"] = HEAD + bytes([0x23]) + struct.pack("<h", 1) + b10 + bytes([0x23]) + struct.pack("<h", -1)
    c["empty.tap"] = b"\x00\x00" * (128 << 10)  # 8063 pilot pulses an entry
    c["puls.pzx"] = PZX_HEAD + pzx_block("PULS", (w(0xffff) + w(600)) * 2000)
    fc = struct.pack("<HHIIHH", 1, 1, 44100, 44100, 1, 8)
    c["chunkloop.wav"] = (b"RIFF" + struct.pack("<I", 100) + b"WAVE" + b"LIST" + struct.pack("<I", 0xfffffff8)
                          + b"fmt " + struct.pack("<I", 16) + fc)
    c["square.wav"] = wav([0, 255] * (128 << 10), rate=192000)
    marks = {"loop12.tzx": "full", "keep19.tzx": "full", "cap12.tzx": "block", "datapos.tzx": "block", "small.tap": "block",
             "cut11.tzx": "block"}
    return {k: (v, marks.get(k)) for k, v in c.items()}


def write(folder):
    out = Path(folder) / "bounds"
    out.mkdir(parents=True, exist_ok=True)
    g = Gen(12345)
    names = []
    for i in range(FUZZ):
        for ext, make in ((".tzx", g.tzx), (".pzx", g.pzx), (".tap", g.tap), (".wav", g.wav)):
            nm = "fuzz-%03d%s" % (i, ext)
            (out / nm).write_bytes(make())
            names.append(nm)
    for k, (v, mark) in crafted().items():
        nm = "c-" + k
        (out / nm).write_bytes(v)
        names.append(nm + (" " + mark if mark else ""))
    (out / "list.txt").write_text("\n".join(names) + "\n", encoding="ascii")


if __name__ == "__main__":
    write(sys.argv[1])
