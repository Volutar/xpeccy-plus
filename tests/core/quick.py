"""The quick tier: libxpeccy's headless benches, built by tests/CMakeLists.txt with no Qt.

Driven by `regress.py quick`. Each bench prints text; expected.txt beside it holds that
text cut into `== <case>` sections, and a case passes when its section is the same.

  z80       tools/z80test: Fuse's per-instruction tests, verdict by its compare.py
  tsconf    tsconf-bench over the Z80 programs in core/tsconf/bin (cases.txt)
  baseconf  baseconf-bench over core/baseconf/bin (cases.txt)
  divmmc    divmmc-bench over core/divmmc/bin (cases.txt): a 48K with a divMMC
  tape      tape-bench over the images core/tape/mktape.py writes
  pok       pok-bench: the .pok reader over core/pok/files, pokes in and out of 16/48/128K
  vfat      vfat-bench: a folder volume taking writes, FatFs as the guest, on a scratch folder
  zxnext    zxnext-bench: debugger memory views, and a Next then a 48K with the Next's hooks gone;
            the KS3 beside it: ddmakit's numbers, every opcode's clocks, its board,
            config mode over the BRAM pages; the twelve lines of the joysticks: NR B2, ports 1F and
            37, the key map, netplay's records
  kbd       kbd-bench over core/kbd/bin (cases.txt): host keys that are combinations, shift first;
            the Kempston mouse's ports
  esp       esp-bench over core/esp/bin (cases.txt): the emulated ESP-01 on the Next's UART, a
            server on 127.0.0.1
  siblings  siblings-bench over core/siblings/folders.txt: which file names are sides of a set
  zxdb      zxdb-bench over core/zxdb/list.txt: the online library's list read, searched, its files'
            names on the disk and in a URL
  zxpic     zxpic-bench: ZX pictures that are no plain screen, each format to dots; bad files refused
  npcard    npcard-bench: netplay's SD card, the host's image to a guest's in memory, every sector
            alike; writes, a guest's drift, a short image's end; 2000 broken messages; the named
            extras at a STATE's end
  npchan    npchan-bench: netplay's stream in virtual time over a line with a rate, a queue, delay
            and loss - messages whole, the line taken, the game's datagrams on time; hostile packets
  brk       brk-bench: breakpoints against the Z80's bus cycles (Read, Fetch, Interrupt) on a 48K
  dsk       dsk-bench: EXTENDED DSK images the bench writes, read by the uPD765 through the +3's ports;
            a 1 MB TRD through the Beta disk's WD1793
  gs        gs-bench: the General Sound mix, original board and NeoGS, on fixed samples and volumes;
            the NeoGS's ZX-DMA from a Pentagon's Z80, against its FPGA sources; the firmwares in
            config/roms: their idle loop skipped, the card as when it is not
  beeper    beeper-bench: the beeper's filter by type - time constants, -3 dB points, the piezo's ring
  phoenix   phoenix-bench: the ZXM-Phoenix core against its board's equations - RAM and ROM pages,
            the ROM set on #37, the multicard's ports and clock, the frame and INT in turbo
  smuc      smuc-bench: SMUC 1.x answers in TR-DOS only, 2.x in any ROM; neither lets the machine's
            #FE see its ports
  joy       joy-bench: a second Kempston on #37, a Fuller on #7F, each machine's decode, beside #1F;
            TR-DOS's hold on the port, the boards with no place for it; the Fuller Box's AY on #3F
            and #5F, its clock and its snapshots
  nmi       nmi-bench: the Beta disk's magic button, held as a level, against the Scorpion's
            schematic - a tap from the 128 menu lands, 48 BASIC never, an edge per return to RAM;
            a tap with netplay's STATE taken while it holds: both machines go on as one
  power     power-bench: the power on every core - nothing of what ran before is left in the RAM,
            the sound card, the divMMC, the registers and the palettes; the NVRAM keeps
  fdtrap    fdtrap-bench: fast disk access's ROM traps - TR-DOS's and +3DOS's delays and byte loops
            run as they are and trapped leave the same registers, memory, controller and disk
  basictype basictype-bench: BASIC typed letter by letter on the 48 BASIC ROMs - the program's bytes as
            the 128K's editor makes them, the RAM as the keyword keys leave it, TR-DOS's prompt
  snapbeta  snapbeta-bench: the Beta disk's WD after a .sna, .z80 or Fuse SZX - the head loaded
            only by one taken in TR-DOS, down after any other, drive empty or not; a 48K's RAM
            in a netplay STATE, all of it
  snow      snow-bench: ULA snow left out of the picture alone (netplay's Turn Off for Now) - the
            picture of a machine without snow, the machine as with it
  tsuline   tsuline-bench: what TSConf's sprites and tiles have time for in a line, over random lines -
            the sums of the dots the original Verilog puts out (core/tsuline/README.md)
  savefail  savefail-bench: the savers on a file that takes no bytes - the error, the disk or tape
            still changed, the old file whole, nothing left beside; HDD and SD sectors not taken;
            a netplay guest's own protected card not written
  tdboot    tdboot-bench: a TR-DOS disk with no boot - its only program or the boot file starts, what
            else is typed ends as before, the file is shown for one load, the disk stays as it is;
            a session with the host's file, a snapshot from the middle of a boot's load; what
            netplay's checksum is made of, a guest's drives and card locks its own after a session
  thread    thread-bench: xStdThread - every thread runs once, also when it ends before detach();
            and no std::thread, std::async, CreateThread or _beginthread is started in src/
            (src/xcore/xthread.h says why)
  vrecfit   vrecfit-bench: the video recorder's sound fitted to the pictures - a stream cut unevenly
            at frame ends stays the stream, host-timed frames stretched to their time
  autosave  autosave-bench: a changed disk or tape into its file by itself - what the machine wrote is
            there, what the format cannot hold or another program wrote is refused, a failed write
            leaves the old file whole; tapes the 48K ROM records
  drivesound drivesound-bench: the floppy drives' sound from res/drives/fdd525 and fdd35 - a 6 ms
            seek as Volutar's engine3 plays it, sample for sample; every join on a rising zero
            crossing; a 3.5" single step as recorded, its motor's picks, the two packs at once

The programs are committed assembled; core/mkbins.py rebuilds them with sjasmplus.
"""

import concurrent.futures as cf
import difflib
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

CORE = Path(__file__).resolve().parent
ROOT = CORE.parent.parent
BUILD = ROOT / "build" / "out" / "tests"
BENCHES = ("z80", "tsconf", "baseconf", "divmmc", "tape", "pok", "vfat", "zxnext", "kbd", "esp", "siblings", "zxdb", "zxpic", "npcard", "npchan", "brk", "dsk", "gs", "beeper", "phoenix", "smuc", "joy", "nmi", "power", "drivesound", "fdtrap", "basictype", "snapbeta", "vrecfit", "snow", "tsuline", "savefail", "autosave", "tdboot", "thread")
EXE = ".exe" if os.name == "nt" else ""
# the qt6-x64 toolchain of packaging/make-dist.ps1, used when nothing else is given
WIN_MINGW = Path(r"C:\Qt\Tools\mingw1120_64")
WIN_CMAKE = Path(r"C:\Qt\Tools\CMake_64\bin")


def parse_cases(bench):
    """bin lines -> [(file, source, [defines])], run lines -> [(case, file, frames, {env})]"""
    path = CORE / bench / "cases.txt"
    bins, runs = [], []
    for n, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        f = shlex.split(line)
        if f[0] == "bin" and len(f) >= 3:
            bins.append((f[1], f[2], f[3:]))
        elif f[0] == "run" and len(f) >= 4:
            env = dict(e.split("=", 1) for e in f[4:])
            runs.append((f[1], f[2], int(f[3]), env))
        else:
            sys.exit(f"{path}:{n}: expected 'bin file source [DEF=V...]' or 'run case file frames [ENV=V...]'")
    return bins, runs


def read_sections(text):
    """`== name` headed sections of a bench's output or of expected.txt, in order"""
    out, cur = {}, None
    for line in text.splitlines():
        if line.startswith("== "):
            cur = line[3:].strip()
            out[cur] = []
        elif cur is not None:
            out[cur].append(line)
    return {k: "\n".join(v) for k, v in out.items()}


def toolchain(args):
    """Environment and cmake configure arguments for the build."""
    env = dict(os.environ)
    cfg = []
    cmake = shutil.which("cmake")
    if os.name == "nt":
        mingw = Path(args.mingw or os.environ.get("XPECCY_MINGW") or WIN_MINGW)
        if (mingw / "bin" / "gcc.exe").exists():
            env["PATH"] = f"{mingw / 'bin'};{env['PATH']}"
            cfg += ["-G", "MinGW Makefiles"]
            zlib = next(mingw.glob("*-w64-mingw32/lib/libz.a"), None)
            if zlib:
                inc = zlib.parent.parent / "include"
                cfg += [f"-DZLIB_LIBRARY={zlib.as_posix()}", f"-DZLIB_INCLUDE_DIR={inc.as_posix()}"]
        elif not shutil.which("gcc"):
            return None, None, f"no MinGW at {mingw}: pass --mingw or set XPECCY_MINGW"
        if not cmake and (WIN_CMAKE / "cmake.exe").exists():
            cmake = str(WIN_CMAKE / "cmake.exe")
    if not cmake:
        return None, None, "no cmake on PATH"
    return env, [cmake] + cfg, None


def build(args):
    env, cfg, err = toolchain(args)
    if err:
        print(f"ERROR    build: {err}")
        return False
    cmake = cfg[0]
    t0 = time.monotonic()
    steps = []
    if not (BUILD / "CMakeCache.txt").exists():
        steps.append(cfg + ["-DCMAKE_BUILD_TYPE=Release", "-S", str(ROOT / "tests"), "-B", str(BUILD)])
    steps.append([cmake, "--build", str(BUILD), "-j", str(os.cpu_count() or 4)])
    for cmd in steps:
        p = subprocess.run(cmd, env=env, capture_output=True, text=True, errors="replace")
        if p.returncode:
            print(f"ERROR    build: {' '.join(cmd[:2])} failed")
            print("\n".join((p.stdout + p.stderr).strip().splitlines()[-15:]))
            return False
    print(f"built in {time.monotonic() - t0:.1f}s", flush=True)
    return True


def run_prog(bench, case):
    """One run of a mailbox bench, in a folder of its own."""
    name, file, frames, cenv = case
    exe = BUILD / f"{bench}-bench{EXE}"
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        env = dict(os.environ)
        env["XPECCY_ROOT"] = str(ROOT)
        for k, v in cenv.items():
            if v.endswith(".img"):
                (Path(tmp) / v).write_bytes(bytes(1 << 20))
            env[k] = v
        cmd = [str(exe), str(CORE / bench / "bin" / file), str(frames)]
        p = subprocess.run(cmd, cwd=tmp, env=env, capture_output=True, text=True, errors="replace", timeout=120)
    out = p.stdout.rstrip("\n")
    if p.returncode:
        out += f"\nexit {p.returncode}: {p.stderr.strip()}"
    return name, out


def bench_prog(bench, jobs):
    _, runs = parse_cases(bench)
    with cf.ThreadPoolExecutor(jobs) as pool:
        return dict(pool.map(lambda c: run_prog(bench, c), runs))


def run_sections(bench, args, rc=True, timeout=120, **kw):
    """A bench that prints its own sections; a failed run (rc: a nonzero exit too) is one of them."""
    p = subprocess.run([str(BUILD / f"{bench}-bench{EXE}")] + args, capture_output=True, text=True,
                       errors="replace", timeout=timeout, **kw)
    res = read_sections(p.stdout)
    for line in p.stderr.splitlines():
        if line.startswith("note: "):
            print(f"{bench}: {line}")
    if (rc and p.returncode) or not res:
        res[f"{bench}-bench"] = f"exit {p.returncode}: {p.stderr.strip()}"
    return res


def bench_tape():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        subprocess.run([sys.executable, str(CORE / "tape" / "mktape.py"), tmp], check=True)
        return run_sections("tape", [tmp], encoding="utf-8")


def bench_pok():
    return run_sections("pok", sorted(str(f) for f in (CORE / "pok" / "files").glob("*.pok")))


def bench_zxdb():
    return run_sections("zxdb", [str(CORE / "zxdb" / "list.txt"), str(ROOT / "library" / "zxdb.txt.gz"), str(ROOT / "library" / "images.txt.gz")], encoding="utf-8")


def bench_siblings():
    return run_sections("siblings", [str(CORE / "siblings" / "folders.txt")], encoding="utf-8")


def bench_brk():
    return run_sections("brk", [], rc=False)


def bench_dsk():
    return run_sections("dsk", [], timeout=300)


def bench_gs():
    roms = ROOT / "config" / "roms"
    return run_sections("gs", [str(roms / "gs105b.rom"), str(roms / "neogs111.rom")], rc=False)


def bench_beeper():
    return run_sections("beeper", [], rc=False)


def bench_phoenix():
    return run_sections("phoenix", [], rc=False)


def bench_smuc():
    return run_sections("smuc", [], rc=False)


def bench_joy():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("joy", [tmp], rc=False)


def bench_nmi():
    return run_sections("nmi", [str(ROOT / "config" / "roms")], rc=False)


def bench_fdtrap():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("fdtrap", [str(ROOT / "config" / "roms"), tmp])


def bench_tdboot():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("tdboot", [str(ROOT / "config" / "roms"), tmp])


def bench_basictype():
    secs = ("lines1", "lines2", "lines3", "keys", "roms", "edit", "trdos", "off")
    with cf.ThreadPoolExecutor(len(secs)) as pool:
        runs = pool.map(lambda s: run_sections("basictype", [str(ROOT / "config" / "roms"), s]), secs)
        return {k: v for r in runs for k, v in r.items()}


def bench_snow():
    return run_sections("snow", [])


def bench_tsuline():
    return run_sections("tsuline", [])


def bench_savefail():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("savefail", [tmp])


def bench_autosave():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("autosave", [str(ROOT / "config" / "roms"), tmp])


def bench_snapbeta():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("snapbeta", [str(ROOT / "config" / "roms"), tmp])


def bench_power():
    return run_sections("power", [], rc=False)


def bench_drivesound():
    return run_sections("drivesound", [str(ROOT / "res" / "drives" / "fdd525"), str(ROOT / "res" / "drives" / "fdd35")])


def bench_zxpic():
    return run_sections("zxpic", [])


def bench_npcard():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("npcard", [tmp])


def bench_npchan():
    return run_sections("npchan", [])


def bench_vrecfit():
    return run_sections("vrecfit", [])


def bench_thread():
    res = run_sections("thread", [])
    src = ROOT / "src"
    found = []
    for f in sorted(f for f in src.rglob("*") if f.suffix in (".cpp", ".h", ".c", ".mm") and f.stem != "xthread"):
        for n, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if "bench_prof_thread" in line:     # the bench's own profiler
                continue
            if re.search(r"\bstd::(thread|jthread|async)\b|\bpthread_create\b|\b(CreateThread|_beginthread(ex)?)\b", line):
                found.append(f"{f.relative_to(ROOT).as_posix()}:{n}: {line.strip()}")
    res["sources"] = "\n".join(found) or "none outside xthread.h"
    return res


def bench_vfat():
    with tempfile.TemporaryDirectory(prefix="xquick-") as tmp:
        return run_sections("vfat", [tmp, "4", "120"], timeout=300)


def bench_zxnext():
    res = {}
    kit = str(CORE / "zxnext" / "bin" / "ddmakit.bin")
    for case, *args in (("switch",), ("debugger",), ("reset",), ("ram",), ("joy",), ("ks3", "board"), ("ks3", "config"), ("ks3", "speed"), ("ks3", "clocks"), ("ks3", kit)):
        p = subprocess.run([str(BUILD / f"zxnext-bench{EXE}"), f"--{case}", *args], capture_output=True, text=True, errors="replace", timeout=120)
        sections = read_sections(p.stdout)
        res.update(sections)
        if p.returncode or not sections:
            res["-".join(["zxnext", case, *(Path(a).stem for a in args)])] = f"exit {p.returncode}: {p.stderr.strip()}"
    return res


def bench_z80():
    """Fuse's tests: (passed, the summary line, the full report)"""
    z80 = ROOT / "tools" / "z80test"
    out = BUILD / "z80-out.txt"
    with open(out, "w") as f:
        p = subprocess.run([str(BUILD / f"z80-coretest{EXE}"), str(z80 / "tests" / "tests.in")], stdout=f, timeout=120)
    if p.returncode:
        return False, f"coretest exit {p.returncode}", ""
    p = subprocess.run([sys.executable, str(z80 / "compare.py"), str(out), str(z80 / "tests" / "tests.expected")],
                       capture_output=True, text=True, errors="replace")
    report = (p.stdout + p.stderr).strip()
    return p.returncode == 0, (report.splitlines() or ["no output"])[0], report


def show_diff(exp, got):
    lines = list(difflib.unified_diff(exp.splitlines(), got.splitlines(), "expected", "got", n=0, lineterm=""))
    for line in lines[2:10]:
        print(f"           {line}")
    if len(lines) > 10:
        print(f"           ... {len(lines) - 10} more")


def run(args, matches):
    """matches(name, key, patterns): regress.py's -k test"""
    benches = args.suite or list(BENCHES)
    bad = [b for b in benches if b not in BENCHES]
    if bad:
        sys.exit(f"no such bench: {', '.join(bad)} (there are: {', '.join(BENCHES)})")
    if not args.no_build and not build(args):
        return 2
    t0 = time.monotonic()
    passed = failed = 0
    for bench in benches:
        if bench == "z80":
            if not matches("fuse", "z80/fuse", args.k):
                continue
            ok, summary, report = bench_z80()
            print(f"{'PASS' if ok else 'FAIL':8} z80/fuse  {summary}")
            if not ok and args.verbose:
                print(report)
            passed, failed = passed + ok, failed + (not ok)
            continue
        got = {"tape": bench_tape, "pok": bench_pok, "vfat": bench_vfat, "zxnext": bench_zxnext,
               "siblings": bench_siblings, "zxdb": bench_zxdb, "zxpic": bench_zxpic, "npcard": bench_npcard, "npchan": bench_npchan, "brk": bench_brk, "dsk": bench_dsk, "gs": bench_gs,
               "beeper": bench_beeper, "phoenix": bench_phoenix, "smuc": bench_smuc, "joy": bench_joy, "nmi": bench_nmi, "power": bench_power, "drivesound": bench_drivesound,
               "fdtrap": bench_fdtrap, "basictype": bench_basictype, "snapbeta": bench_snapbeta, "vrecfit": bench_vrecfit, "snow": bench_snow, "tsuline": bench_tsuline, "savefail": bench_savefail, "autosave": bench_autosave, "tdboot": bench_tdboot, "thread": bench_thread}.get(bench, lambda: bench_prog(bench, args.jobs))()
        got = {k: v for k, v in got.items() if matches(k, f"{bench}/{k}", args.k)}
        exp_path = CORE / bench / "expected.txt"
        exp = read_sections(exp_path.read_text(encoding="utf-8")) if exp_path.exists() else {}
        if args.bless:
            exp.update(got)
            exp_path.write_text("".join(f"== {k}\n{v}\n" for k, v in exp.items()), encoding="utf-8")
            print(f"blessed  {bench}: {len(got)} cases")
            continue
        for name, out in got.items():
            key = f"{bench}/{name}"
            if name not in exp:
                failed += 1
                print(f"FAIL     {key}  no expected output")
            elif out == exp[name]:
                passed += 1
                print(f"PASS     {key}")
            else:
                failed += 1
                print(f"FAIL     {key}")
                show_diff(exp[name], out)
        if not args.k:
            for name in exp:
                if name not in got:
                    failed += 1
                    print(f"FAIL     {bench}/{name}  not run")
    if args.bless:
        return 0
    print(f"\n{passed} passed, {failed} failed in {time.monotonic() - t0:.1f}s")
    return 1 if failed else 0
