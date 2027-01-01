"""Screenshots for the user manual: python tools/manual.py shots [NAME...]

Each docs/manual/shots/<name>.json says how one picture is made:

    {
      "config": {"GENERAL": {"machine": "ZX48K"}},   settings on top of the factory ones;
                                                     {media} in a value as in "args"
      "args": ["-s", "2"],                           command line of the program;
                                                     {media} is the folder of shots/make_media.py
      "files": {"GAME.TAP": {"url": "...", "sha256": "..."}}
                                                     put into {media} too: what the repository
                                                     may not carry, as a game, downloaded once
                                                     into build/manual-files (from a .zip, the
                                                     file of that name in it, or "member")
      "bezels": ["walnut.png", "walnut.json"]        files of {media} put into the config's
                                                     bezels/ folder, as a skin of its own
      "prepare": ["{media}/GAME.TAP", "--bench", "2400", "--bench-save", "{media}/game.sna"]
                                                     a run with no window before the shot, as
                                                     to get into a game for a snapshot
      "service": ["netplay_lobby.py", "18791"]       a script of shots/ run with Python for as
                                                     long as the shot, as a server the picture
                                                     needs; its arguments after its name, the
                                                     program in XP_EXE
      "steps": [["wait", 3000], ["run", "run-action key.tapewin"]],
      "frames": [{"n": 1, "widget": "QMenuBar"}],    numbered frames around widgets
      "crop": {"widget": "QToolBar", "pad": 6}       or [x, y, w, h]; none = the whole window
      "zoom": 2, "badges": "top"                     whole-pixel zoom; numbers above the frames
                                                     ("inside": in their top left corner)
      "capture": "menus"                             the window with the menus open-menu opened;
                                                     "crop": {"menus": true, "top": true} then
    }

A step is ["wait", ms], ["run", "<control port command>"], or ["click", "<widget>",
dx, dy] - a click at that point of a widget of the window in front (a page of
Options, a tab); "click-nowait" and "run-nowait" for what opens a menu or a
dialog. The picture is the window "winshot" takes when the steps are done: a menu
or dialog open over the main window, a tool window, or the main
window. A frame is {"n", "widget"} or
{"n", "rect": [x, y, w, h]}, in the picture's own coordinates; "widget" is an
object name or a class name, as the control port's widget-rect takes it ("widgets":
a list, framed as one). A frame goes round its widget; "pad" is the most it may
stand out of it, for a label close by that no frame names (0: on its edge; a
"rect" frame, -2: inside it).

The program runs with a fresh copy of the factory settings, on a desktop of its
own on Windows (nothing shows on yours), and is stopped when the picture is
taken. XP_EXE picks the program; by default the newest build\\dist\\*-win-x64 (Qt 6).
Needs Pillow.
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
def free_port():
    # one nothing listens on, so no other copy of the program - another session's,
    # or one of yours - takes the commands
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]
ACCENT = (230, 60, 110) # frames and badges: reads on the dark picture and the light bars
DESKTOP = "xpeccy_manual_shots"
SEP = "\\" if os.name == "nt" else "/"
NEUTRAL_HOME = "C:\\Users\\Player\\" if os.name == "nt" else "/home/player/"


def find_exe():
    env = os.environ.get("XP_EXE")
    if env:
        return Path(env)
    dists = sorted((ROOT / "build" / "dist").glob("*-win-x64"), key=lambda p: p.stat().st_mtime)
    if not dists:
        sys.exit("no build in build/dist: build one, or set XP_EXE")
    return dists[-1] / ("xpeccy-plus.exe" if os.name == "nt" else "xpeccy-plus")


def write_config(cfg, extra):
    # The settings a first start writes (res/fallback/config.conf), with a few
    # keys changed: no first-start question, and the paths a page shows - someone's
    # own home folder must not end up in the manual. No sound out: a game playing on
    # a hidden desktop is heard all the same.
    sets = {"GENERAL": {"start": "last"},
        "SOUND": {"volume.master": "0"},
        "VIDEO": {"scrDir": NEUTRAL_HOME + "Pictures", "rec.dir": NEUTRAL_HOME + "Videos",
            "rec.ffmpeg": NEUTRAL_HOME + "FFmpeg" + SEP + "ffmpeg" + (".exe" if os.name == "nt" else "")}}
    for sec, keys in extra.items():
        sets.setdefault(sec, {}).update(keys)
    out, sec = [], None

    def rest():
        # what is left of a section goes at its end
        for k, v in sets.pop(sec, {}).items():
            out.append(f"{k} = {v}")

    for ln in (ROOT / "res" / "fallback" / "config.conf").read_text(encoding="utf-8").splitlines():
        s = ln.strip()
        if s.startswith("[") and s.endswith("]"):
            rest()
            sec = s[1:-1]
        elif "=" in s and not s.startswith("#"):
            k = s.split("=", 1)[0].strip()
            if k in sets.get(sec, {}):
                ln = f"{k} = {sets[sec].pop(k)}"
        out.append(ln)
    rest()
    for sec_name, keys in sets.items():
        out += ["", f"[{sec_name}]", ""] + [f"{k} = {v}" for k, v in keys.items()]
    (cfg / "config.conf").write_text("\n".join(out) + "\n", encoding="utf-8")


def start_hidden(cmd, cwd):
    # CreateProcess on a desktop of its own: the windows exist and paint, unseen
    import ctypes
    from ctypes import wintypes
    user32, kernel32 = ctypes.windll.user32, ctypes.windll.kernel32
    user32.CreateDesktopW.restype = wintypes.HANDLE
    if not user32.CreateDesktopW(DESKTOP, None, None, 0, 0x10000000, None):
        sys.exit("cannot create a desktop for the shots")

    class SI(ctypes.Structure):
        _fields_ = [("cb", wintypes.DWORD), ("r", wintypes.LPWSTR), ("desk", wintypes.LPWSTR),
            ("title", wintypes.LPWSTR), ("x", wintypes.DWORD), ("y", wintypes.DWORD),
            ("xs", wintypes.DWORD), ("ys", wintypes.DWORD), ("xc", wintypes.DWORD),
            ("yc", wintypes.DWORD), ("fill", wintypes.DWORD), ("flags", wintypes.DWORD),
            ("show", wintypes.WORD), ("r2", wintypes.WORD), ("r3", ctypes.c_void_p),
            ("i", wintypes.HANDLE), ("o", wintypes.HANDLE), ("e", wintypes.HANDLE)]

    class PI(ctypes.Structure):
        _fields_ = [("hp", wintypes.HANDLE), ("ht", wintypes.HANDLE),
            ("pid", wintypes.DWORD), ("tid", wintypes.DWORD)]

    si = SI(cb=ctypes.sizeof(SI), desk=DESKTOP)
    pi = PI()
    line = ctypes.create_unicode_buffer(subprocess.list2cmdline([str(c) for c in cmd]))
    if not kernel32.CreateProcessW(None, line, None, None, False, 0, None, str(cwd),
            ctypes.byref(si), ctypes.byref(pi)):
        sys.exit("cannot start the program")
    kernel32.CloseHandle(pi.ht)
    return pi.pid, pi.hp


def stop(pid, handle):
    if handle is not None:
        import ctypes
        ctypes.windll.kernel32.TerminateProcess(handle, 0)
        ctypes.windll.kernel32.CloseHandle(handle)
    else:
        pid.kill()


class Port:
    def __init__(self, num):
        self.num = num
        self.held = []      # connections waiting for an answer that comes late
        self.connect()

    def connect(self):
        for _ in range(100):
            try:
                self.sock = socket.create_connection(("127.0.0.1", self.num), timeout=2)
                break
            except OSError:
                time.sleep(0.2)
        else:
            sys.exit(f"the program does not answer on port {self.num}")
        self.read()

    def read(self, wait=10.0):
        # every answer ends with the "> " prompt
        data = b""
        self.sock.settimeout(wait)
        while not data.endswith(b"> "):
            chunk = self.sock.recv(65536)
            if not chunk:
                break
            data += chunk
        return data.decode("utf-8", "replace")[:-2].strip()

    def run(self, command):
        self.sock.sendall(command.encode("utf-8") + b"\n")
        return self.read()

    def send(self, command):
        # What opens a menu or a dialog answers only when it closes, and while it is
        # open this connection gets nothing more: the next commands go on a new one
        self.sock.sendall(command.encode("utf-8") + b"\n")
        self.held.append(self.sock)
        self.connect()
        return "sent"


def click_in(port, widget, dx, dy, tmp, wait=True, button=""):
    command = f"click-widget {widget} {dx} {dy} {button}".strip()
    return port.run(command) if wait else port.send(command)


def union(rects):
    x0 = min(r[0] for r in rects)
    y0 = min(r[1] for r in rects)
    return [x0, y0, max(r[0] + r[2] for r in rects) - x0, max(r[1] + r[3] for r in rects) - y0]


def rect_of(port, widget):
    ans = port.run(f"widget-rect {widget}")
    try:
        return [int(v) for v in ans.split()[:4]]
    except ValueError:
        sys.exit(f"widget-rect {widget}: {ans}")


BADGE = 11          # radius of a number's circle
STROKE = 3          # a frame's line
OUTSET = STROKE + 1     # a frame goes round its widget, a pixel clear of it
APART = 2           # the least clear gap between two frames


def outsets(rects, width, height, caps):
    """How far each frame stands out of its widget on each side (left, top, right,
    bottom): OUTSET; less, down to inside the widget, where a neighbour's widget is
    close, so two frames stay APART; and inside the picture. A widget within
    another's rectangle (a field in its group) does not count. caps: a frame's own
    "pad", the most it stands out anywhere (a label close by that no frame names)."""
    out = []
    for i, (x, y, w, h) in enumerate(rects):
        side = [OUTSET] * 4
        if caps[i] is not None:
            side = [min(v, caps[i]) for v in side]
        for j, (x2, y2, w2, h2) in enumerate(rects):
            if i == j:
                continue
            gx = max(x2 - (x + w), x - (x2 + w2))     # the gap across, < 0 if they overlap
            gy = max(y2 - (y + h), y - (y2 + h2))     # the gap down
            if gx < 0 and gy < 0:
                continue
            if gy < 0 <= gx:        # side by side: the sides facing each other
                k = 2 if x2 >= x + w else 0
                side[k] = min(side[k], (gx - APART) // 2)
            elif gx < 0 <= gy:      # one above the other
                k = 3 if y2 >= y + h else 1
                side[k] = min(side[k], (gy - APART) // 2)
        side[0] = min(side[0], x)
        side[1] = min(side[1], y)
        side[2] = min(side[2], width - (x + w))
        side[3] = min(side[3], height - (y + h))
        out.append(side)
    return out


def annotate(img, frames, crop, zoom=1, top=False, inside=False):
    """Crop, zoom, then frame the widgets; the numbers go in a clear margin - on the
    left, or above for a strip such as the status bar - each joined to its frame, so
    they cover nothing of the window. Inside: in the frame's top left corner, for
    panels side by side whose title bars have room there."""
    from PIL import Image, ImageDraw, ImageFont
    ox = oy = 0
    if crop:
        x, y, w, h = crop
        box = (max(x, 0), max(y, 0), min(x + w, img.width), min(y + h, img.height))
        img = img.crop(box)
        ox, oy = box[0], box[1]
    if zoom != 1:   # whole pixels, as the program draws them
        img = img.resize((img.width * zoom, img.height * zoom), Image.NEAREST)
    if not frames:
        return img
    r = BADGE
    def wide(n):
        return 4 * (len(str(n)) - 1)
    widest = max(wide(fr["n"]) for fr in frames)
    margin = 0 if inside else 2 * (r + widest) + 12
    if top:
        out = Image.new("RGBA", (img.width, img.height + margin), (0, 0, 0, 0))
        out.paste(img, (0, margin))
    else:
        out = Image.new("RGBA", (img.width + margin, img.height), (0, 0, 0, 0))
        out.paste(img, (margin, 0))
    d = ImageDraw.Draw(out)
    font = ImageFont.truetype(str(ROOT / "DejaVuSansMono.ttf"), 15)
    rects = []
    for fr in frames:
        x, y, w, h = [v * zoom for v in fr["rect"]]
        x -= ox * zoom
        y -= oy * zoom
        if top:
            y += margin
        else:
            x += margin
        rects.append([x, y, w, h])
    # a rect given by hand was fitted to a frame 2 px inside it: drawn so still
    sides = outsets(rects, out.width, out.height, [fr.get("pad", -2 if fr.get("hand") else None) for fr in frames])
    for fr, (x, y, w, h), (pl, pt, pr, pb) in zip(frames, rects, sides):
        # round the widget
        box = [x - pl, y - pt, x + w - 1 + pr, y + h - 1 + pb]
        d.rounded_rectangle(box, radius=4 + max(0, min(pl, pt, pr, pb)), outline=ACCENT, width=STROKE)
        if inside:
            # "at": where the number goes from the frame's corner, for a frame too
            # small to hold it
            at = fr.get("at", [r + 4, r + 4])
            dx, dy = {"left": [-14, 12], "right": [w + 14, 12]}.get(at, at) if isinstance(at, str) else at
            cx, cy = x + dx, y + dy
        elif top:
            # "at": over the frame's "left" or "right" end, or that far from its left,
            # when two frames side by side would put their numbers together
            at = fr.get("at", w // 2)
            dx = {"left": r + 6, "right": w - r - 6}.get(at, w // 2) if isinstance(at, str) else at
            cx, cy = x + dx, r + 2
            d.line([cx, cy + r, cx, box[1] + 1], fill=ACCENT, width=STROKE)
        else:
            # level with a short frame's middle, near a tall one's top
            cy = y + h // 2 if h <= 4 * r else y + 2 * r
            cy = min(max(cy, r + 1), out.height - r - 2)
            cx = r + 2 + widest     # the numbers' middles in a line
            d.line([cx + r + wide(fr["n"]), cy, box[0] + 1, cy], fill=ACCENT, width=STROKE)
        # a number of two digits: the circle drawn out sideways to hold them
        hw = r + wide(fr["n"])
        d.rounded_rectangle([cx - hw, cy - r, cx + hw, cy + r], radius=r, fill=ACCENT, outline=(255, 255, 255), width=2)
        d.text((cx, cy), str(fr["n"]), font=font, fill=(255, 255, 255), anchor="mm",
            stroke_width=1, stroke_fill=(255, 255, 255))
    return out


def fetch(name, src, media):
    import hashlib
    import io
    import zipfile
    url = src["url"]
    cache = ROOT / "build" / "manual-files" / url.rsplit("/", 1)[-1]
    if not cache.exists():
        print(f"  download {url}")
        cache.parent.mkdir(parents=True, exist_ok=True)
        # curl, not urllib: Python's own certificate check fails on some sites a browser opens;
        # and a browser's name, as some close the connection on curl's own
        if subprocess.run(["curl", "-fsSL", "-A", "Mozilla/5.0", "-o", str(cache), url]).returncode:
            cache.unlink(missing_ok=True)
            sys.exit(f"cannot download {url}")
    data = cache.read_bytes()
    if hashlib.sha256(data).hexdigest() != src["sha256"]:
        sys.exit(f"{cache}: not the file the shot was made with (sha256)")
    if cache.suffix.lower() == ".zip":
        data = zipfile.ZipFile(io.BytesIO(data)).read(src.get("member", name))
    (media / name).write_bytes(data)


# the program keeps which files open with it here, not where Windows looks: the picture shows
# none of your programs and changes nothing of yours
TYPES_KEY = "Software\\XpeccyPlusShots"


def drop_types_key():
    if os.name == "nt":
        subprocess.run(["reg", "delete", "HKCU\\" + TYPES_KEY, "/f"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def shoot(src, name, exe):
    os.environ["XPECCY_FILE_TYPES_KEY"] = TYPES_KEY     # Windows
    drop_types_key()
    spec = json.loads((src / "shots" / f"{name}.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory() as tmp:
        if os.name != "nt":
            for var in ("XDG_CONFIG_HOME", "XDG_DATA_HOME"):
                os.environ[var] = str(Path(tmp) / var)
        cfg = Path(tmp) / "config"
        shutil.copytree(exe.parent / "config", cfg)
        # {media}: the tape and disk of shots/make_media.py, made afresh for each shot.
        # Not in tmp: the Disk Manager shows the path, and a temp path has the user's name
        if os.name == "nt":
            media = Path(os.environ.get("PUBLIC", "C:\\Users\\Public")) / "Documents" / "Xpeccy+ manual"
        else:
            media = Path("/tmp/xpeccy-manual")
        write_config(cfg, {sec: {k: str(v).replace("{media}", str(media)) for k, v in keys.items()}
            for sec, keys in spec.get("config", {}).items()})
        sys.path.insert(0, str(src / "shots"))
        import make_media
        make_media.main(media)
        for fname, fsrc in spec.get("files", {}).items():
            fetch(fname, fsrc, media)
        # files of {media} that are the configuration's own skins (an overlay and its JSON)
        for fname in spec.get("bezels", []):
            (cfg / "bezels").mkdir(parents=True, exist_ok=True)
            shutil.copy(media / fname, cfg / "bezels" / fname)
        prep = [a.replace("{media}", str(media)) for a in spec.get("prepare", [])]
        if prep:
            res = subprocess.run([str(c) for c in [exe, "--confdir", cfg, "--no-log"] + prep],
                cwd=exe.parent, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=600)
            if res.returncode:
                sys.exit(f"prepare: exit code {res.returncode}")
        args = [a.replace("{media}", str(media)) for a in spec.get("args", [])]
        # on the command line, so that Options shows the port as a first start has it
        num = free_port()
        cmd = [exe, "--confdir", cfg, "--no-log", "--control-port", num] + args
        svc = None
        if spec.get("service"):
            sv = spec["service"]
            svc = subprocess.Popen([sys.executable, "-I", str(src / "shots" / sv[0])] + [str(a) for a in sv[1:]],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=dict(os.environ, XP_EXE=str(exe)))
            time.sleep(1)
        if os.name == "nt" and not os.environ.get("XP_VISIBLE"):
            pid, handle = start_hidden(cmd, exe.parent)
        else:
            pid, handle = subprocess.Popen([str(c) for c in cmd], cwd=exe.parent), None
        try:
            port = Port(num)
            port.run("bezel-light 0")     # the hexagons' running light held: the same shot each time
            for step in spec.get("steps", []):
                if step[0] == "wait":
                    time.sleep(step[1] / 1000)
                elif step[0] == "click-popup":
                    # into the menu that is open, dx dy from its corner; what the item
                    # opens may hold the answer, so the next commands go on a new line
                    ans = port.run(f"winshot {Path(tmp) / 'where.png'}").split()
                    if not ans or ans[0] != "ok":
                        sys.exit(f"winshot: {' '.join(ans)}")
                    print(f"  click-popup: {port.send(f'click {int(ans[1]) + step[1]} {int(ans[2]) + step[2]}')}")
                elif step[0] in ("click", "click-nowait"):
                    button = step[4] if len(step) > 4 else ""
                    print(f"  {step[0]} {step[1]}: {click_in(port, *step[1:4], tmp, step[0] == 'click', button)}")
                elif step[0] == "run-nowait":
                    print(f"  {step[1]}: {port.send(step[1])}")
                else:
                    print(f"  {step[1]}: {port.run(step[1])}")
            frames = [dict(fr, hand="rect" in fr, rect=fr.get("rect") or union([rect_of(port, w)
                for w in fr.get("widgets", [fr.get("widget")])])) for fr in spec.get("frames", [])]
            crop = spec.get("crop")
            if isinstance(crop, dict) and ("widget" in crop or "widgets" in crop):
                rects = [rect_of(port, w) for w in crop.get("widgets", [crop.get("widget")])]
                p = crop.get("pad", 0)
                x0 = min(r[0] for r in rects) - p
                y0 = min(r[1] for r in rects) - p
                x1 = max(r[0] + r[2] for r in rects) + p
                y1 = max(r[1] + r[3] for r in rects) + p
                crop = [x0, y0, x1 - x0, y1 - y0]
            raw = Path(tmp) / "raw.png"
            menus = spec.get("capture") == "menus"
            ans = port.run(f"{'winshot-menus' if menus else 'winshot'} {raw}")
            if not ans.startswith("ok"):
                sys.exit(f"winshot: {ans}")
            if isinstance(crop, dict) and "menus" in crop:
                # around the open menus; "top" takes it up to the window's top edge,
                # where the menu bar is
                rects = [[int(v) for v in ln.split()[1:5]] for ln in ans.splitlines() if ln.startswith("menu ")]
                if not rects:
                    sys.exit("no menu is open")
                p = crop.get("pad", 16)
                x0 = min(r[0] for r in rects) - p
                y0 = 0 if crop.get("top") else min(r[1] for r in rects) - p
                x1 = max(r[0] + r[2] for r in rects) + p
                y1 = max(r[1] + r[3] for r in rects) + p
                crop = [x0, y0, x1 - x0, y1 - y0]
        finally:
            stop(pid, handle)
            if svc:
                svc.terminate()
                svc.wait()
            time.sleep(0.5)     # the files are let go of with the process
            drop_types_key()
            shutil.rmtree(media, ignore_errors=True)
        from PIL import Image
        img = annotate(Image.open(raw).convert("RGBA"), frames, crop,
            spec.get("zoom", 1), spec.get("badges") == "top", spec.get("badges") == "inside")
        out = src / "images" / f"{name}.png"
        out.parent.mkdir(exist_ok=True)
        img.save(out, optimize=True)
        print(f"  {out.relative_to(ROOT)} {img.width}x{img.height}")


def main(src, names):
    exe = find_exe()
    print(f"program: {exe}")
    if not names:
        names = sorted(p.stem for p in (src / "shots").glob("*.json"))
    for name in names:
        print(name)
        shoot(src, name, exe)
