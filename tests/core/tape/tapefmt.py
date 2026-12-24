"""The pieces of TZX and PZX images mktape.py and mkbounds.py build them from."""

import struct

TZX_HEAD = b"ZXTape!\x1a" + bytes([1, 20])


def w(n):
    return struct.pack("<H", n)


def l3(n):
    return struct.pack("<I", n)[:3]


def tzx_block(bid, payload):
    return bytes([bid]) + payload


def pzx_block(tag, payload):
    return tag.encode("ascii") + struct.pack("<I", len(payload)) + payload


def pzx_head(major, minor, *strings):
    return pzx_block("PZXT", bytes([major, minor]) + b"\0".join(s.encode("utf-8") for s in strings))
