#!/usr/bin/env python3
"""Netplay's bench: every case run as each side of a session, against the reference.

A side is one run of the app with --bench-np L/N (xcore/npsync.cpp): it makes every
slot's input from the case's script, its own slot's at once and the others' late by
--late frames (from --seed), runs on guessing them and goes back when one comes in
different. The reference is the same session with nothing late. Each side has to end
on the reference's machine - RAM, CPU, PC, T, the frames hash over the final frames,
the last checksum - and log the same checksum and picture at every final frame end.
A side that never went back proves nothing: it is flagged.

The cases are regress.py's suites (tests/suites, the corpus in XPECCY_CORPUS). Their
--bench-keys are slot 0's; --noise has every slot press its joystick at random. A case
with --bench-full mixes its sound as real play does (the sound thread's copy, seeded again
after a rollback); the rest run in fast mode.
Each case also runs as a session of one (--np-local, no checksums), which the reference
of one slot (a checksum every frame) has to equal: the peer's path is the session's, and
taking a checksum leaves the machine as it was. --no-single leaves that out.

--keep-logs keeps the checksum logs, to hold another host's against (the same
machine on Windows and Linux logs the same).

  netplay_bench.py [suite...] [-k PATTERN] [--sides 2,4] [--late 1-8] [--seed N]
                   [--noise N] [--portable] [--no-single] [--frames N] [-j N] [--app DIR]
                   [--keep-logs DIR]
"""

import argparse
import concurrent.futures as cf
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import regress as R  # noqa: E402

NP_RE = re.compile(r"^np: slot (\d+) of (\d+), late (\d+)-(\d+), seed (\d+): (\d+) frames, (\d+) rollbacks "
                   r"\((\d+) frames run again, deepest (\d+)\), (\d+) stalls, (\d+) barriers, (\d+) events, (\d+) broken", re.M)
SUM_RE = re.compile(r"^np: checksum (\w+), (\d+) sums at ([\d.]+) us each", re.M)
MACHINE = ("ram", "cpu", "pc", "T")


def run(case, app, corpus, extra, timeout, frames):
    """One run of a case with these arguments: the hashes, np's counts, the checksum log."""
    image = corpus / case.file
    if case.file and not image.exists():
        return {"error": f"missing image {image}"}
    with tempfile.TemporaryDirectory(prefix="xnp-") as tmp:
        cfg = Path(tmp) / "config"
        shutil.copytree(app / "config", cfg)
        log = Path(tmp) / "np.log"
        cmd = [str(app / R.EXE), "--confdir", str(cfg), "-m", case.machine]
        try:
            cmd += R.set_up(case, corpus, cfg, Path(tmp))
            image = R.home_copy(case, image, Path(tmp))
        except OSError as e:
            return {"error": f"setup: {e}"}
        if case.how == "auto":
            cmd += ["--autostart", str(image)]
        elif case.how == "open":
            cmd += [str(image)]
        cmd += ["--bench-skip", str(case.skip), "--bench", str(frames or case.frames), "--bench-hash"]
        cmd += case.extra + extra
        if "--bench-np" in extra:
            cmd += ["--bench-np-log", str(log)]
        try:
            p = subprocess.run(cmd, cwd=app, capture_output=True, timeout=timeout)
        except subprocess.TimeoutExpired:
            return {"error": f"timeout after {timeout}s"}
        out = p.stdout.decode("latin-1", "replace")
        res = {}
        m = R.HASH_RE.search(out)
        if not m:
            tail = (out + p.stderr.decode("latin-1", "replace")).strip().splitlines()[-3:]
            return {"error": f"no hash line (exit {p.returncode}): {' | '.join(tail)}"}
        res.update(zip(R.FIELDS, m.groups()))
        m = NP_RE.search(out)
        if m:
            res.update(zip(("slot", "slots", "lmin", "lmax", "seed", "final", "rollbacks", "replayed",
                            "deepest", "stalls", "barriers", "events", "broken"), (int(g) for g in m.groups())))
        m = SUM_RE.search(out)
        if m:
            res["checksum"], res["sums"], res["us"] = m.group(1), int(m.group(2)), float(m.group(3))
        if "flash loading is on" in out:
            res["flash"] = 1
        if log.exists():
            res["log"] = log.read_text(encoding="ascii").splitlines()
    return res


def log_diff(a, b):
    """The first frame end two checksum logs part at, or None"""
    for x, y in zip(a, b):
        if x != y:
            return x.split()[0]
    if len(a) != len(b):
        return f"length {len(a)}/{len(b)}"
    return None


def np_args(slot, slots, late, args):
    return ["--bench-np", f"{slot}/{slots}", "--bench-np-late", late, "--bench-np-seed", str(args.seed),
            "--bench-np-noise", str(args.noise)] + (["--bench-np-portable"] if getattr(args, "portable", False) else [])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("suite", nargs="*", help="suites in tests/suites (default: all)")
    ap.add_argument("-k", action="append", default=[], help="only cases whose name matches (glob, repeatable)")
    ap.add_argument("--app", help="staged build folder (default: newest dev build in build/dist)")
    ap.add_argument("--corpus", help="image folder (default: $XPECCY_CORPUS)")
    ap.add_argument("--sides", default="2,4", help="session sizes, each run as every side (2,4)")
    ap.add_argument("--late", default="1-8", help="how late the other slots' input comes, frames (1-8)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--noise", type=int, default=10, help="joystick presses of every slot, in 100 frames (10)")
    ap.add_argument("--portable", action="store_true", help="rollbacks take the input back from the hold's bytes")
    ap.add_argument("--no-single", dest="single", action="store_false",
                    help="skip the reference of one slot against --np-local (run by default)")
    ap.add_argument("--frames", type=int, default=0, help="frames instead of the case's (an hour: 180000)")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument("--timeout", type=int, default=900)
    ap.add_argument("--keep-logs", metavar="DIR", help="keep every run's checksum log there")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    app = R.find_app(args.app)
    corpus = R.env_path(args.corpus, "XPECCY_CORPUS", "corpus")
    names = args.suite or R.all_suites()
    # a case that is a session already (suites/netplay.txt) is not made one again
    cases = [c for s in names for c in R.load_suite(s)
             if R.matches(c.name, c.key, args.k) and "--bench-np" not in c.extra]
    if not cases:
        sys.exit("no cases")
    sizes = [int(x) for x in args.sides.split(",") if x]
    # every run: (case, what, extra)
    runs = []
    for c in cases:
        for n in sizes:
            runs.append((c, f"ref{n}", np_args(0, n, "0-0", args)))
            for side in range(n):
                runs.append((c, f"{side}/{n}", np_args(side, n, args.late, args)))
        if args.single:
            runs.append((c, "ref1", ["--bench-np", "0/1"]))
            runs.append((c, "local", ["--np-local"]))
    print(f"app {app.name}, {len(cases)} cases, {len(runs)} runs, {args.jobs} at a time; late {args.late}, "
          f"seed {args.seed}, noise {args.noise}", flush=True)
    t0 = time.monotonic()
    res = {}
    with cf.ThreadPoolExecutor(args.jobs) as pool:
        futs = {pool.submit(run, c, app, corpus, extra, args.timeout, args.frames): (c, what)
                for c, what, extra in sorted(runs, key=lambda r: -r[0].cost)}
        for f in cf.as_completed(futs):
            c, what = futs[f]
            res[(c.key, what)] = f.result()
            if args.verbose:
                r = res[(c.key, what)]
                print(f"  {c.key:28} {what:6} {r.get('error', '')}", flush=True)
    print(f"done in {time.monotonic() - t0:.0f}s", flush=True)
    if args.keep_logs:
        # suite_case_ref2.log, suite_case_1of2.log...: to compare another host's runs with
        keep = Path(args.keep_logs)
        keep.mkdir(parents=True, exist_ok=True)
        for (key, what), r in res.items():
            if "log" in r:
                name = f"{key.replace('/', '_')}_{what.replace('/', 'of')}.log"
                (keep / name).write_text("\n".join(r["log"]) + "\n", encoding="ascii")
    bad = 0
    for c in cases:
        notes, wrong = [], []
        for n in sizes:
            ref = res[(c.key, f"ref{n}")]
            if "error" in ref:
                wrong.append(f"ref{n}: {ref['error']}")
                continue
            if ref.get("broken"):
                wrong.append(f"ref{n}: {ref['broken']} broken")
            rb = []
            for side in range(n):
                r = res[(c.key, f"{side}/{n}")]
                if "error" in r:
                    wrong.append(f"{side}/{n}: {r['error']}")
                    continue
                diff = [k for k in ("frames",) + MACHINE + ("checksum",) if r.get(k) != ref.get(k)]
                at = log_diff(r.get("log", []), ref.get("log", []))
                if at:
                    diff.append(f"log from {at}")
                if r.get("broken"):
                    diff.append(f"{r['broken']} broken")
                if diff:
                    wrong.append(f"{side}/{n}: " + ", ".join(diff))
                rb.append(f"{r.get('rollbacks', 0)}")
                if r.get("stalls"):
                    notes.append(f"{side}/{n} {r['stalls']} stalls")
                if not r.get("rollbacks"):
                    notes.append(f"{side}/{n} never went back")
            notes.append(f"N={n} rollbacks " + "/".join(rb) + f", {ref.get('us', 0):.0f} us/sum")
            if ref.get("flash"):
                notes.append("flash loading on")
        if args.single:
            a, b = res[(c.key, "ref1")], res[(c.key, "local")]
            if "error" in a or "error" in b:
                wrong.append(f"single: {a.get('error') or b.get('error')}")
            else:
                d = [k for k in MACHINE if a.get(k) != b.get(k)]
                if d:
                    wrong.append("single: " + ", ".join(d))
        bad += bool(wrong)
        print(f"{'DIFFERS' if wrong else 'same':8} {c.key:28} " + "; ".join(wrong + notes), flush=True)
    print(f"{len(cases) - bad} same, {bad} differ")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
