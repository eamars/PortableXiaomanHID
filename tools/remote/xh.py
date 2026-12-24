"""Drive the XiaomanHID unit over Wi-Fi: her face's commands, the display's numbers, the log, new firmware or a new face.

usage (repo venv):  venv\\Scripts\\python.exe tools\\remote\\xh.py [--host xiaoman-<n>.local] <command> [args]
Without --host it drives the one unit on the network (find).

  find                        the units on the network: name and address
  status                      firmware, Wi-Fi, memory and her state
  express <name>              one of her faces: smile, shy, thinking... (her face pack's: GET /faces lists them)
  look <dir> [--ms 2000]      left right up down centre
  say <text>                  in the speech bubble
  demo on|off                 she cycles expressions and lines by herself
  rotate 0|90|180|270         portrait (0, 180) or landscape (90, 270), kept
  events [--follow]           what happens to her, in words (touches, knocks, pickups...), as her agent is told
  her on|off                  her own agent answers her events and the chat (on), or not: another agent drives her
  screen [file.png]           what the screen shows, as LVGL draws it
  log [--follow]              the unit's log
  ota [firmware.bin]          upload the build of the device it is (devices/<device>/build) and wait until it runs and
                              is kept
  face [name | face.bin]      upload a girl's face, tools/face_bake/board/<name>.bin (xiaoman); on the Tab5 its own
                              (board/tab5/), with the fonts, onto its card. It restarts
  locations                   the places she can be in (tools/face_bake/make_location.py), onto the Tab5's card. It restarts
  fonts                       only the fonts (tools/fonts/make_tab5_fonts.py) and the pinyin dictionary, onto the Tab5's card
  restart
  touch <x> <y> [<to_x> <to_y>] [--ms 100]
                              a touch at x, y on the screen as she is drawn (to to_x, to_y: a stroke; --ms 700 or
                              more without moving: a hold); it goes into her events as a real one
  record <script.json> [out.gif] [--fps 20] [--seed N]
                              her, frame by frame, as the board draws her: her clock is stopped and moved on a frame
                              at a time, and the script's events happen at their times (see tools/remote/*.json)
  harness-setup [settings.json] [--tz POSIX_TZ]
                              give her agent harness its settings and character (harness/settings/local.json for
                              Claude-chan, deepseek.json for DeepSeek-chan; her character from harness/characters/),
                              with this computer's address for the engine; --tz is the time zone she reads the time
                              in, e.g. "CET-1CEST,M3.5.0,M10.5.0/3" (UTC if left out). Each character keeps her own
                              transcripts, memories and mood on the unit, in a folder named by her character file
  chat <text>                 a message for her (or /status, /compact, /reload); prints the chat until she is done.
                              The same in a browser: http://xiaoman-<n>.local/chat
  file <path> [upload]        a file of her storage, e.g. claude_chan/conv/000001.jsonl; with a local file, replaces it
  backup <folder>             every file of her storage into a folder on this computer, each checked by its size
  restore <folder>            every file of such a folder back into her storage, each read back and compared
  measure [--seconds 90] [--no-demo]
                              what the screen costs: refreshes, their time and how much of the screen each redraws,
                              while she idles, talks and moves (with the demo running unless --no-demo)
"""

import argparse
import socket
import hashlib
import io
import json
import pathlib
import sys
import time
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[2]
# Each device's firmware as idf.py builds it, by the name its /status gives ("device"; a firmware from before says none)
BUILDS = {"face": ROOT / "devices" / "face" / "build" / "XiaomanHID.bin",
          "tab5": ROOT / "devices" / "tab5" / "build" / "XiaomanTab5.bin"}


def find(seconds=2.0):
    """The units on the network, by mDNS (each announces _xiaoman._tcp): [(name, address)]"""
    from zeroconf import ServiceBrowser, Zeroconf
    found = {}

    class Listener:
        def add_service(self, zc, kind, name):
            info = zc.get_service_info(kind, name, 2000)
            if info and info.parsed_addresses():
                found[name.split(".")[0]] = info.parsed_addresses()[0]

        update_service = add_service

        def remove_service(self, zc, kind, name):
            pass

    zc = Zeroconf()
    try:
        ServiceBrowser(zc, "_xiaoman._tcp.local.", Listener())
        time.sleep(seconds)
    finally:
        zc.close()
    return sorted(found.items())


def default_host(device=None):
    """The one unit on the network, or the one of a kind ("face": her own unit, "tab5"), for a tool that is made for
    one. A unit on firmware from before ADR-009 announces no _xiaoman service and answers at xiaoman.local, so with
    none found that is tried (to update such a unit)"""
    units = find()
    if device is not None:
        units = [(n, a) for n, a in units if Unit(a).get_json("/status").get("device", "face") == device]
    if len(units) > 1:
        sys.exit("More than one unit: give --host, one of " + ", ".join(f"{n}.local ({a})" for n, a in units))
    return units[0][1] if units else "xiaoman.local"


class Unit:
    def __init__(self, host):
        self.base = f"http://{host}"

    def request(self, path, method="GET", body=None, timeout=10):
        req = urllib.request.Request(self.base + path, data=body, method=method)
        if body is not None:
            req.add_header("Content-Type", "application/octet-stream")
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.read(), r.headers

    def get_json(self, path):
        return json.loads(self.request(path)[0])

    def post(self, path, body=b"", timeout=10):
        return self.request(path, "POST", body, timeout)[0].decode(errors="replace").strip()

    def wait_back(self, timeout=60):
        """Wait until the unit answers again after a restart; its /status"""
        time.sleep(3)
        end = time.time() + timeout
        while time.time() < end:
            try:
                return self.get_json("/status")
            except (urllib.error.URLError, OSError, ValueError):
                time.sleep(1)
        sys.exit("the unit did not come back")


def elf_sha(firmware):
    return hashlib.sha256(firmware.with_suffix(".elf").read_bytes()).hexdigest()[:16]


def measure(unit, seconds, demo):
    """One window a second: what the display did, and what she was doing at its end"""
    if demo:
        unit.post("/demo?on=1")
    time.sleep(2)
    unit.get_json("/stats")                                  # start a fresh window
    classes = {}
    end = time.time() + seconds
    while time.time() < end:
        time.sleep(1)
        s = unit.get_json("/stats")
        her = unit.get_json("/status")["her"]
        # Only the move between the layouts redraws the whole screen, so a window with a full redraw had a move in it
        kind = "moving" if s["full_flushes"] or her["moving"] else "talking" if her["talking"] or her["bubble"] else "idle"
        c = classes.setdefault(kind, {"s": 0, "refreshes": 0, "us": 0, "max_us": 0, "px": 0, "full": 0, "max_px": 0})
        c["s"] += s["window_ms"] / 1000
        c["refreshes"] += s["refreshes"]
        c["us"] += s["refresh_avg_us"] * s["refreshes"]
        c["max_us"] = max(c["max_us"], s["refresh_max_us"])
        c["px"] += s["flushed_px"]
        c["max_px"] = max(c["max_px"], s["flushed_max_px"])
        c["full"] += s["full_flushes"]
        screen = s["screen_px"]
    if demo:
        unit.post("/demo?on=0")

    print(f"{'':8} {'seconds':>7} {'refr/s':>7} {'avg ms':>7} {'max ms':>7} {'per refr':>9} "
          f"{'max refr':>9} {'at 30/s':>8} {'full':>5}")
    for kind, c in sorted(classes.items()):
        n = max(c["refreshes"], 1)
        print(f"{kind:8} {c['s']:7.0f} {c['refreshes'] / c['s']:7.1f} {c['us'] / n / 1000:7.1f} "
              f"{c['max_us'] / 1000:7.1f} {c['px'] / n / screen:8.1%} {c['max_px'] / screen:8.1%} "
              f"{c['px'] / c['s'] / 30 / screen:7.1%} {c['full']:5d}")
    print("per refr: share of the screen one refresh redraws; at 30/s: the share redrawn per frame at 30 frames a second, "
          "as the mockup counts it; full: refreshes that redrew the whole screen")


def record(unit, script_path, out, fps, seed=0):
    """Record her as the board draws her: stop her clock, then for each frame do the script's events that are due, move
    the clock on one frame and take the screen. The script is a JSON list of [seconds, command, args...], with the
    commands express, look (dir, ms), say (text), tap (x, y: into her events; her face does not change by itself),
    rotate (deg), nudge (x: px/s pushed into her bangs), wear (an item of her wardrobe, or none), chat (text: a message for her agent, waited for until she is
    done; her clock stays stopped meanwhile, so the frames show what she chose, not how long she thought), and end. With a seed she starts from rest and her random choices
    (blinks, glances) are a fixed sequence, as tools/face_bake/animate.py draws them. Returns the frames"""
    from PIL import Image
    script = sorted(json.loads(pathlib.Path(script_path).read_text(encoding="utf-8")), key=lambda e: e[0])
    end = next((e[0] for e in script if e[1] == "end"), script[-1][0] + 3)
    frame_ms = 1000 // fps
    actions = {
        "express": lambda name: unit.post(f"/express?name={name}"),
        "look": lambda d, ms=2000: unit.post(f"/look?dir={d}&ms={ms}"),
        "say": lambda text: unit.post("/say", text.encode()),
        "tap": lambda x, y: unit.post(f"/touch?x={x}&y={y}"),
        "rotate": lambda deg: unit.post(f"/rotate?deg={deg}"),
        "nudge": lambda x: unit.post(f"/nudge?x={x}"),
        "wear": lambda item, kind="accessory": unit.post(f"/wear?item={item}&kind={kind}"),
        "chat": lambda text: chat(unit, text),
        "end": lambda: None,
    }
    frames, at, t0 = [], 0, time.time()
    unit.post("/clock?run=0" + (f"&seed={seed}" if seed else ""))
    try:
        for n in range(int(end * 1000) // frame_ms):
            now = n * frame_ms
            while at < len(script) and script[at][0] * 1000 <= now:
                actions[script[at][1]](*script[at][2:])
                at += 1
            unit.post(f"/clock?step={frame_ms}")
            frames.append(Image.open(io.BytesIO(unit.request("/screen")[0])).convert("RGB"))
            if n % 50 == 0:
                print(f"{now / 1000:5.1f} s of {end} s ({time.time() - t0:.0f} s)", flush=True)
    finally:
        unit.post("/clock?run=1")
    # One palette for every frame, so colours do not flicker from frame to frame
    sample = Image.new("RGB", (frames[0].width, frames[0].height * 8))
    for i, f in enumerate(frames[:: max(1, len(frames) // 8)][:8]):
        sample.paste(f, (0, i * f.height))
    palette = sample.quantize(255, method=Image.Quantize.FASTOCTREE)   # keeps her blue irises, which median cut lost
    gif = [f.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG) for f in frames]
    gif[0].save(out, save_all=True, append_images=gif[1:], duration=frame_ms, loop=0, optimize=False)
    print(f"{len(frames)} frames, {pathlib.Path(out).stat().st_size // 1024} KB: {out}")
    return frames


def harness_setup(unit, host, tz, path=None):
    """Her settings for the unit: the computer's engine at this computer's address as the unit sees it"""
    path = pathlib.Path(path) if path else ROOT / "harness" / "settings" / "local.json"
    settings = json.loads(path.read_text(encoding="utf-8"))
    character = (path.parent / settings["character"]).resolve()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect((socket.gethostbyname(host), 80))   # no packet is sent: this picks the address facing the unit
        here = s.getsockname()[0]
    settings.update(host=here, character=character.name)
    if tz:
        settings["tz"] = tz
    unit.request("/file?path=" + character.name, "PUT", character.read_bytes())
    unit.request("/file?path=settings.json", "PUT", json.dumps(settings, indent=2).encode())
    at = chat_end(unit)   # before the reload, so following the chat sees it
    unit.post("/chat", b"/reload")
    print(f"her engine: {here}:{settings['port']}, model {settings['model']}; character {character.name}; "
          f"time zone {tz or 'UTC'}")
    chat_follow(unit, at)


def chat_end(unit):
    """Where the chat ends now"""
    at = 0
    while True:
        text, headers = unit.request(f"/chat/log?from={at}")
        at = int(headers["X-Chat-Next"])
        if not text:
            return at


def chat_follow(unit, at, timeout=600):
    """Print the chat from `at` until she has started and finished"""
    started, end = False, time.time() + timeout
    while time.time() < end:
        text, headers = unit.request(f"/chat/log?from={at}")
        at = int(headers["X-Chat-Next"])
        sys.stdout.write(text.decode("utf-8", errors="replace"))
        sys.stdout.flush()
        busy = headers["X-Busy"] == "1"
        started = started or busy or b"you> " in text
        if started and not busy and not text:
            return
        time.sleep(0.3)


def fonts(unit):
    """The fonts of the Tab5's screens, and the dictionary of its Chinese typing, onto its card"""
    for path in sorted((ROOT / "tools" / "fonts" / "tab5").glob("*.bin")):
        print(f"{path.stem}:", unit.post(f"/font?name={path.stem}", path.read_bytes(), timeout=300).strip())
    pinyin = ROOT / "devices" / "tab5" / "components" / "pinyin" / "google" / "dict_pinyin.dat"
    print("pinyin:", unit.post("/pinyin", pinyin.read_bytes(), timeout=300).strip())


def backup(unit, folder):
    files = unit.get_json("/files")
    folder.mkdir(parents=True, exist_ok=True)
    total = 0
    for f in files:
        data = unit.request(f"/file?path={f['path']}", timeout=120)[0]
        if len(data) != f["size"]:
            sys.exit(f"{f['path']}: {len(data)} bytes read, {f['size']} listed")
        out = folder / f["path"]
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(data)
        total += len(data)
    (folder / "files.json").write_text(json.dumps(files, indent=1))
    print(f"{len(files)} files, {total} bytes, into {folder}")


def restore(unit, folder):
    files = json.loads((folder / "files.json").read_text())
    for f in files:
        data = (folder / f["path"]).read_bytes()
        unit.request(f"/file?path={f['path']}", "PUT", data, timeout=300)
        if unit.request(f"/file?path={f['path']}", timeout=120)[0] != data:
            sys.exit(f"{f['path']}: read back differs")
    print(f"{len(files)} files restored from {folder}, each read back the same")


def chat(unit, text):
    at = chat_end(unit)
    unit.post("/chat", text.encode())
    chat_follow(unit, at)


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")      # her replies, also when written to a file
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host")
    ap.add_argument("command")
    ap.add_argument("args", nargs="*")
    ap.add_argument("--ms", type=int)
    ap.add_argument("--seconds", type=int, default=90)
    ap.add_argument("--no-demo", action="store_true")
    ap.add_argument("--follow", action="store_true")
    ap.add_argument("--fps", type=int, default=20)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--tz")
    a = ap.parse_args()
    cmd, args = a.command, a.args
    if cmd == "find":
        for n, address in find():
            print(f"{n}.local  {address}")
        return
    a.host = a.host or default_host()
    unit = Unit(a.host)

    if cmd == "status":
        print(json.dumps(unit.get_json("/status"), indent=1))
    elif cmd == "express":
        print(unit.post(f"/express?name={args[0]}"))
    elif cmd == "look":
        print(unit.post(f"/look?dir={args[0]}&ms={a.ms or 2000}"))
    elif cmd == "say":
        print(unit.post("/say", " ".join(args).encode()))
    elif cmd == "demo":
        print(unit.post(f"/demo?on={0 if args and args[0] == 'off' else 1}"))
    elif cmd == "rotate":
        print(unit.post(f"/rotate?deg={args[0]}"))
    elif cmd == "touch":
        to = f"&to_x={args[2]}&to_y={args[3]}" if len(args) >= 4 else ""
        print(unit.post(f"/touch?x={args[0]}&y={args[1]}{to}&ms={a.ms or 100}"))
    elif cmd == "record":
        record(unit, args[0], args[1] if len(args) > 1 else ROOT / "logs" / "her.gif", a.fps, a.seed)
    elif cmd == "events":
        at = 0 if not a.follow else int(unit.request("/events?from=4294967295")[1]["X-Events-Next"])
        while True:
            text, headers = unit.request(f"/events?from={at}")
            sys.stdout.write(text.decode(errors="replace"))
            sys.stdout.flush()
            at = int(headers["X-Events-Next"])
            if not a.follow:
                break
            time.sleep(1)
    elif cmd == "her":
        print(unit.post(f"/her?on={0 if args and args[0] == 'off' else 1}") if args else unit.request("/her")[0].decode())
    elif cmd == "screen":
        from PIL import Image
        out = pathlib.Path(args[0] if args else ROOT / "logs" / "screen.png")
        Image.open(io.BytesIO(unit.request("/screen")[0])).save(out)
        print(out)
    elif cmd == "log":
        at = 0
        while True:
            text, headers = unit.request(f"/log?from={at}")
            sys.stdout.write(text.decode(errors="replace"))
            sys.stdout.flush()
            at = int(headers["X-Log-Next"])
            if not a.follow:
                break
            time.sleep(1)
    elif cmd == "ota":
        path = pathlib.Path(args[0]) if args else BUILDS[unit.get_json("/status").get("device", "face")]
        want = elf_sha(path) if not args else None
        t = time.time()
        print(unit.post("/ota", path.read_bytes(), timeout=120), f"({path.stat().st_size // 1024} KB, {time.time() - t:.0f} s)")
        status = unit.wait_back(150)   # a firmware on trial that froze answers slowly, or not until it is replaced
        new = status["elf_sha256"]
        # A new firmware is kept once it shows it works (up to 90 s); else the unit goes back to the one before
        end = time.time() + 150
        while status.get("firmware_check", {}).get("state") == "checking" and time.time() < end:
            time.sleep(3)
            try:
                status = unit.get_json("/status")
            except (urllib.error.URLError, OSError, ValueError):
                continue    # restarting: back to the one before
        check = status.get("firmware_check", {})
        if status["elf_sha256"] != new or check.get("state") == "checking":
            sys.exit(f"the firmware {new} did not show it works: running {status['elf_sha256']}, the one before"
                     if status["elf_sha256"] != new else f"the firmware {new} is still being checked")
        if want is not None and not want.startswith(new):
            sys.exit(f"running {new}, NOT the new build {want}" +
                     (f" (firmware {check['failed']} failed and was replaced)" if check.get("failed") else ""))
        print(f"running {new}" + ("" if want is None else " (the new build)") + ", kept")
    elif cmd == "face":
        device = unit.get_json("/status").get("device", "face")
        folder = ROOT / "tools" / "face_bake" / "board" / ("tab5" if device == "tab5" else "")
        what = args[0] if args else "xiaoman"
        path = pathlib.Path(what) if what.endswith(".bin") else folder / f"{what}.bin"
        t = time.time()
        if device == "tab5":
            fonts(unit)
        print(unit.post("/face", path.read_bytes(), timeout=300), f"({time.time() - t:.0f} s)")
        print("her:", unit.wait_back()["her"])
    elif cmd == "locations":
        found = sorted((ROOT / "tools" / "face_bake" / "board" / "tab5" / "locations").glob("*.bin"))
        if not found:
            sys.exit("none made yet: venv\\Scripts\\python.exe tools\\face_bake\\make_location.py")
        for path in found:
            print(f"{path.stem}:", unit.post(f"/location?name={path.stem}", path.read_bytes(), timeout=300).strip())
        print(unit.post("/restart"))
        unit.wait_back()
    elif cmd == "fonts":
        fonts(unit)
    elif cmd == "restart":
        print(unit.post("/restart"))
        unit.wait_back()
    elif cmd == "harness-setup":
        harness_setup(unit, a.host, a.tz, args[0] if args else None)
    elif cmd == "chat":
        chat(unit, " ".join(args))
    elif cmd == "file":
        if len(args) > 1:
            print(unit.request(f"/file?path={args[0]}", "PUT", pathlib.Path(args[1]).read_bytes(), timeout=60)[0].decode())
        else:
            sys.stdout.buffer.write(unit.request(f"/file?path={args[0]}", timeout=60)[0])
    elif cmd == "backup":
        backup(unit, pathlib.Path(args[0]))
    elif cmd == "restore":
        restore(unit, pathlib.Path(args[0]))
    elif cmd == "measure":
        measure(unit, a.seconds, not a.no_demo)
    else:
        sys.exit(f"unknown command {cmd}")


if __name__ == "__main__":
    main()
