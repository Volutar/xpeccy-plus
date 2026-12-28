#!/usr/bin/env python3
"""Make library/images.txt.gz: which game a tape, disk or snapshot is, by its SHA-1.

    python tools/zxdb_images.py pokemaster.db

pokemaster.db is the database of ZX Pokemaster (https://github.com/ladyeklipse/ZX-Pokemaster,
MIT, Copyright (c) 2021 Elia Iliashenko), whose files carry their ZXDB entries. Only its
hashes and entry numbers are taken, for the games that have a .pok in library/zxdb.txt.gz:
Xpeccy+ offers cheats for a game it knows. The database is no longer updated, so this is run
again only if the list gets many more .pok files. The same files give the same list.

The format is ASCII text, gzip, a record a line:

    #   comments
    V   tab, format
    entry id, then for each image a space and the first 12 hex digits of its SHA-1, unpacked

An image that belongs to several of these games is left out.
"""

import argparse
import gzip
import sqlite3
import sys
from collections import defaultdict
from pathlib import Path

FORMAT = 1
DIGITS = 12
LIBRARY = Path(__file__).parent.parent / "library"
EMPTY = "da39a3ee5e6b"              # a file with nothing in it


def with_pokes(path):
    """The entries of the list that have a P line."""
    found, entry = set(), 0
    with gzip.open(path, "rt", encoding="utf-8") as text:
        for line in text:
            if line.startswith("E\t"):
                entry = int(line.split("\t", 2)[1])
            elif line.startswith("P\t"):
                found.add(entry)
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("db", type=Path, help="pokemaster.db")
    parser.add_argument("-l", "--list", type=Path, default=LIBRARY / "zxdb.txt.gz")
    parser.add_argument("-o", "--out", type=Path, default=LIBRARY / "images.txt.gz")
    args = parser.parse_args()
    games = with_pokes(args.list)
    owners = defaultdict(set)
    base = sqlite3.connect(f"{args.db.resolve().as_uri()}?mode=ro", uri=True)
    for entry, sha in base.execute("SELECT game_zxdb_id, sha1 FROM game_file WHERE length(sha1) = 40"):
        if entry in games:
            owners[sha[:DIGITS].lower()].add(entry)
    owners.pop(EMPTY, None)
    images = defaultdict(list)
    for sha, found in owners.items():
        if len(found) == 1:
            images[found.pop()].append(sha)
    count = sum(map(len, images.values()))
    if count < 20000:
        sys.exit("too few images, nothing written")
    out = [
        "# Derived from ZX Pokemaster, https://github.com/ladyeklipse/ZX-Pokemaster, by tools/zxdb_images.py of Xpeccy+",
        "# MIT License, Copyright (c) 2021 Elia Iliashenko: see README.md",
        f"V\t{FORMAT}",
    ]
    out += [" ".join([str(entry), *sorted(images[entry])]) for entry in sorted(images)]
    args.out.write_bytes(gzip.compress(("\n".join(out) + "\n").encode("ascii"), 9, mtime=0))
    print(f"{len(images)} games, {count} images, {args.out.stat().st_size} bytes")


if __name__ == "__main__":
    main()
