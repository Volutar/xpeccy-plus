#!/usr/bin/env python3
"""Make library/zxdb.txt.gz, the list File > Online Library searches, from ZXDB.

ZXDB (https://github.com/zxdb/ZXDB) is the database behind Spectrum Computing, under the
Open Database License 1.0. The list is a database derived from it, under the same license
(library/README.md); this script is how it is made.

    python tools/zxdb_index.py ZXDB_mysql.sql.zip

takes the dump as it is downloaded from there and writes the list. The same dump gives
the same list. With --news it also writes a line with its date and its text's SHA-256, which
Xpeccy+ asks for to see if there is a newer list (.github/workflows/library.yml).

What goes in: entries for the Spectrum and its clones that have a tape, disk or snapshot the
program opens on spectrumcomputing.co.uk. What does not: entries ZXDB marks as denied
distribution or still for sale, entries whose publisher or an author refused in full or in
part, compilations with any of those in them, and files kept under /denied/ or on other sites.

The format is UTF-8 text, gzip, a record a line, fields split by tabs:

    #   comments
    V   format, date of the dump
    M   machine id, name
    G   genre id, group, name; group: g game, d demo, p program, m magazine, c compilation
    E   entry id, title, year, machine id, genre id, authors, publishers, other titles,
        score x100, votes; authors, publishers and other titles are split by '|'
    F   path, size in bytes, publisher and year when not the entry's, note
    S   as F: a picture of the program's loading or opening screen, or one of the game itself
        if it has neither; the note says which. All are .scr files, but a PNG or GIF comes first
        if it is better than any of them: a better kind, or as good and of an earlier release
    W   id of its page on maps.speccy.cz, of several the one named most like the title
    P   path, size in bytes: a .pok file, of several the one named most like the title first

F, S, W and P belong to the E above them, the best F and S first.
"""

import argparse
import gzip
import hashlib
import io
import re
import sys
import zipfile
from collections import defaultdict
from difflib import SequenceMatcher
from pathlib import Path

FORMAT = 1                          # also the 1 of "zxdb-1" in library.yml and LIB_NEWS_URL (libwin.cpp)
ENTRIES_MIN = 20000                 # fewer: the dump is not what this script knows
TABLES = {
    "aliases", "authors", "contents", "downloads", "entries", "genretypes", "labels", "machinetypes",
    "permissions", "publishers", "releases", "scores", "webrefs",
}
# other computers: SAM Coupe, QL, ZX80, ZX81, Jupiter ACE, Z88, Lambda 8300, AT Computer System
OTHER_MACHINES = {16, 17, 18, 19, 20, 21, 22, 23, 24, 28, 29, 32, 34}
DENIED = {"D", "S", "*"}
MEDIA = {8, 10, 11, 17, 22}         # tape, snapshot, disk, Interface 2 cartridge, BUGFIX tape
POKES = 74
SCREENS = {1: "loading screen", 3: "opening screen", 2: "game screen"}     # the best first
SCREEN_SIZE = 6912
PICTURES = (".png", ".gif")
PICTURE_MAX = 1 << 20
MAPS = "http://maps.speccy.cz/map.php?id="
# what the program opens, the one to try first at the head
EXTS = ["tzx", "pzx", "tap", "trd", "scl", "dsk", "udi", "fdi", "td0", "szx", "z80", "sna", "nex", "snx",
        "spg", "hfe", "wav"]
MACHINE_NAMES = {
    1: "16K", 2: "16K/48K", 3: "48K", 4: "48K/128K", 5: "128K", 7: "+2", 8: "+3", 9: "+2A/+3", 10: "+2B",
    15: "Scorpion", 25: "ZX Evolution", 26: "ZX-Uno", 27: "ZX Spectrum Next",
}
INSERT = re.compile(r"^INSERT INTO `(\w+)` \((.*?)\) VALUES")
ESCAPES = {"n": "\n", "r": "\r", "0": "\0", "t": "\t"}


def values(row):
    """The values of one "(...)" row of the dump, without its brackets."""
    out = []
    i, size = 0, len(row)
    while i < size:
        if row[i] == "'":
            i += 1
            text = []
            while True:
                char = row[i]
                if char == "\\":
                    text.append(ESCAPES.get(row[i + 1], row[i + 1]))
                    i += 2
                elif char != "'":
                    text.append(char)
                    i += 1
                elif row[i + 1:i + 2] == "'":
                    text.append("'")
                    i += 2
                else:
                    i += 1
                    break
            out.append("".join(text))
        else:
            end = row.find(",", i)
            end = size if end < 0 else end
            word = row[i:end].strip()
            out.append(None if word == "NULL" else float(word) if "." in word else int(word))
            i = end
        while i < size and row[i] in ", ":
            i += 1
    return out


def read_dump(stream):
    """{table: [row as a dict]} for TABLES."""
    data = {name: [] for name in TABLES}
    rows = cols = None
    for line in stream:
        found = INSERT.match(line)
        if found:
            rows = data.get(found.group(1))
            cols = re.findall(r"`(\w+)`", found.group(2))
        elif rows is not None and line.startswith("\t("):
            line = line.rstrip("\r\n")
            rows.append(dict(zip(cols, values(line[2:-2]))))
            if line.endswith(";"):
                rows = None
    empty = [name for name, got in data.items() if not got]
    if empty:
        sys.exit("not a ZXDB dump: no rows in " + ", ".join(sorted(empty)))
    return data


def clean(text):
    return re.sub(r"[\t\r\n|]+", " ", str(text)).strip()


def genre_group(name):
    if name.startswith(("Compilation: Magazines", "Electronic Magazine", "E-Book", "Book:")):
        return "m"
    if name.startswith(("Compilation", "Covertape", "Box Set")):
        return "c"
    if name.startswith("Demoscene") or name in ("Tech Demo", "Animation", "Advertising"):
        return "d"
    if re.match(r"[\w-]*( \w+)? ?Game: ", name):
        return "g"
    return "p"


def genre_name(name):
    # "Arcade Game: Maze" -> "Arcade: Maze", "Game: Board" -> "Board"
    name = re.sub(r"^Game: ", "", name)
    return name.replace(" Game: ", ": ").replace("Demoscene: ", "")


def file_ext(path):
    parts = path.rsplit("/", 1)[-1].lower().split(".")
    if parts[-1] == "zip":
        parts.pop()
    return parts[-1] if len(parts) > 1 else ""


def file_order(row):
    note = row["comments"] or ""
    return (
        row["is_demo"] or 0,
        row["filetype_id"] == 22,       # a fixed copy: after the original
        row["release_seq"] or 0,
        bool(note),
        re.sub(r"\d+", lambda num: num.group().zfill(4), note.lower()),
        EXTS.index(file_ext(row["file_link"])),
        row["file_link"],
    )


def is_scr(file):
    return file["file_link"].lower().endswith(".scr")


def is_screen(file):
    size = file["file_size"] or 0
    if is_scr(file):
        return size == SCREEN_SIZE
    return file["file_link"].lower().endswith(PICTURES) and 0 < size <= PICTURE_MAX


def squash(text):
    return "".join(ch for ch in text.lower() if ch.isalnum())


def poke_order(file, title):
    """By likeness to the title, as another game's may be among them, then the shorter name."""
    name = squash(file["file_link"].rsplit("/", 1)[-1].rsplit(".", 1)[0])
    bare = squash(re.split(r"[(.]", file["file_link"].rsplit("/", 1)[-1])[0])
    return -SequenceMatcher(None, title, bare).ratio(), len(name), file["file_link"]


def release_name(file, publishers, years):
    key, seq = file["entry_id"], file["release_seq"]
    if not seq:
        return ""
    year = file["release_year"] or years.get((key, seq)) or ""
    return ", ".join(str(part) for part in (*publishers[key, seq], year) if part)


def make(data, date):
    labels = {row["id"]: clean(row["name"]) for row in data["labels"]}
    genres = {row["id"]: row["text"] for row in data["genretypes"]}
    machines = {row["id"]: row["text"] for row in data["machinetypes"]}
    refused = {row["label_id"] for row in data["permissions"] if row["permissiontype_id"] in ("D", "P")}
    scores = {row["entry_id"]: row for row in data["scores"]}

    authors, publishers, titles, years = defaultdict(list), defaultdict(list), defaultdict(list), {}
    closed = set()
    for row in sorted(data["authors"], key=lambda row: (row["entry_id"], row["author_seq"])):
        for label in (row["label_id"], row["team_id"]):
            if label in labels and labels[label] not in authors[row["entry_id"]]:
                authors[row["entry_id"]].append(labels[label])
            if label in refused:
                closed.add(row["entry_id"])
    for row in sorted(data["publishers"], key=lambda row: (row["entry_id"], row["release_seq"], row["publisher_seq"])):
        publishers[row["entry_id"], row["release_seq"]].append(labels[row["label_id"]])
        if row["label_id"] in refused:
            closed.add(row["entry_id"])
    closed.update(row["id"] for row in data["entries"] if row["availabletype_id"] in DENIED)
    # what holds a closed one is closed, and so is what holds that
    more = closed
    while more:
        more = {row["container_id"] for row in data["contents"] if row["entry_id"] in more} - closed
        closed |= more
    for row in data["aliases"]:
        titles[row["entry_id"]].append(clean(row["title"]))
    for row in data["releases"]:
        years[row["entry_id"], row["release_seq"]] = row["release_year"]

    files, screens, pokes = defaultdict(list), defaultdict(list), defaultdict(list)
    for row in data["downloads"]:
        path = row["file_link"]
        if not path.startswith(("/pub/", "/zxdb/")) or re.search(r"[\t|\\]|/\.\.?/", path):
            continue
        if row["filetype_id"] == POKES:
            pokes[row["entry_id"]].append(row)
        elif row["filetype_id"] in SCREENS:
            if is_screen(row):
                screens[row["entry_id"]].append(row)
        elif row["filetype_id"] in MEDIA and file_ext(path) in EXTS:
            files[row["entry_id"]].append(row)

    maps = {}
    own_titles = {row["id"]: squash(row["title"]) for row in data["entries"]}
    for row in data["webrefs"]:
        if row["link"].startswith(MAPS):
            page = clean(row["link"][len(MAPS):])
            like = SequenceMatcher(None, own_titles.get(row["entry_id"], ""), squash(page.split("_")[0])).ratio()
            maps.setdefault(row["entry_id"], []).append((-like, len(page), page))
    maps = {key: min(pages)[2] for key, pages in maps.items()}

    entries = []
    for row in data["entries"]:
        if row["machinetype_id"] in OTHER_MACHINES:
            continue
        if row["id"] in files and row["id"] not in closed:
            entries.append(row)
    entries.sort(key=lambda row: (row["title"].lower(), row["id"]))

    out = [
        "# Derived from ZXDB, https://github.com/zxdb/ZXDB, by tools/zxdb_index.py of Xpeccy+",
        "# Open Database License (ODbL) 1.0, https://opendatacommons.org/licenses/odbl/1-0/",
        f"V\t{FORMAT}\t{date}",
    ]
    for key in sorted({row["machinetype_id"] for row in entries} - {None}):
        out.append(f"M\t{key}\t{MACHINE_NAMES.get(key, machines[key])}")
    for key in sorted({row["genretype_id"] for row in entries} - {None}):
        out.append(f"G\t{key}\t{genre_group(genres[key])}\t{genre_name(genres[key])}")
    count = count_scr = 0
    for row in entries:
        key = row["id"]
        title = clean(row["title"])
        own = list(dict.fromkeys(name for name in sorted(titles[key]) if name != title))
        score = scores.get(key)
        out.append("\t".join(str(part) for part in (
            "E", key, title, years.get((key, 0)) or "", row["machinetype_id"] or "", row["genretype_id"] or "",
            "|".join(authors[key]), "|".join(publishers[key, 0]), "|".join(own),
            round(score["score"] * 100) if score else "", score["votes"] if score else "")))
        for file in sorted(files[key], key=file_order):
            release = release_name(file, publishers, years)
            note = clean(file["comments"] or "")
            if file["filetype_id"] == 22:
                note = ", ".join(part for part in ("bug fix", note) if part)
            if file["is_demo"]:
                note = ", ".join(part for part in ("demo version", note) if part)
            out.append(f"F\t{file['file_link']}\t{file['file_size'] or ''}\t{release}\t{note}".rstrip("\t"))
            count += 1
        kinds = list(SCREENS)
        shown = sorted(screens[key], key=lambda file: (
            kinds.index(file["filetype_id"]), file["release_seq"] or 0, not is_scr(file), bool(file["comments"]), file["file_link"]))
        # the best, the .scr files after it, and one of the game only for want of another .scr
        scrs = [file for file in shown if is_scr(file)]
        scrs = [file for file in scrs if file["filetype_id"] != 2] or scrs[:1]
        for file in shown[:1] + [file for file in scrs if file is not shown[0]]:
            note = ", ".join(part for part in (SCREENS[file["filetype_id"]], clean(file["comments"] or "")) if part)
            out.append(f"S\t{file['file_link']}\t{file['file_size']}\t{release_name(file, publishers, years)}\t{note}")
            count_scr += 1
        if key in maps:
            out.append(f"W\t{maps[key]}")
        for file in sorted(pokes[key], key=lambda file: poke_order(file, own_titles[key])):
            out.append(f"P\t{file['file_link']}\t{file['file_size'] or ''}".rstrip("\t"))
    print(f"{len(entries)} entries, {count} files, {count_scr} screens, {sum(row['id'] in maps for row in entries)} maps, "
          f"{sum(len(pokes[row['id']]) for row in entries)} .pok files")
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("dump", type=Path, help="ZXDB_mysql.sql.zip")
    parser.add_argument("-o", "--out", type=Path, default=Path(__file__).parent.parent / "library" / "zxdb.txt.gz")
    parser.add_argument("--news", type=Path, help="write the list's date and its text's SHA-256 here")
    args = parser.parse_args()
    with zipfile.ZipFile(args.dump) as pack:
        info = next(item for item in pack.infolist() if item.filename.endswith(".sql"))
        with pack.open(info) as raw:
            data = read_dump(io.TextIOWrapper(raw, "utf-8", newline="\n"))
    date = "%04d-%02d-%02d" % info.date_time[:3]
    text = make(data, date)
    if text.count("\nE\t") < ENTRIES_MIN:
        sys.exit("too few entries, nothing written")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(gzip.compress(text.encode("utf-8"), 9, mtime=0))
    if args.news:
        digest = hashlib.sha256(text.encode("utf-8")).hexdigest()
        args.news.write_text(f"{date} {digest}\n", encoding="ascii", newline="\n")
    print(f"{args.out}: {args.out.stat().st_size} bytes, {len(text)} characters")


if __name__ == "__main__":
    main()
