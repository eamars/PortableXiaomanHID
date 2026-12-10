"""Drive the XiaomanHID unit over Wi-Fi: her face's commands, the display's numbers, the log, new firmware or a new face.

usage (repo venv):  venv\\Scripts\\python.exe tools\\remote\\xh.py [--host xiaoman.local] <command> [args]

  status                      firmware, Wi-Fi, memory and her state
  express <name>              neutral happy laugh wink shy surprised thinking sad pout sleepy
  look <dir> [--ms 2000]      left right up down centre
  say <text>                  in the speech bubble
  demo on|off                 she cycles expressions and lines by herself
  rotate 90|270               the other landscape
  touches                     the touches since the last read
  screen [file.png]           what the screen shows, as LVGL draws it
  log [--follow]              the unit's log
  ota [firmware.bin]          upload build/XiaomanHID.bin and wait until the unit runs it
  face [face.bin]             upload tools/face_bake/board/xiaoman.bin; the unit restarts
  restart
  measure [--seconds 90] [--no-demo]
                              what the screen costs: refreshes, their time and how much of the screen each redraws,
                              while she idles, talks and moves (with the demo running unless --no-demo)
"""

import argparse
import hashlib
import io
import json
import pathlib
import sys
import time
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[2]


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


def elf_sha():
    return hashlib.sha256((ROOT / "build" / "XiaomanHID.elf").read_bytes()).hexdigest()[:16]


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


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="xiaoman.local")
    ap.add_argument("command")
    ap.add_argument("args", nargs="*")
    ap.add_argument("--ms", type=int, default=2000)
    ap.add_argument("--seconds", type=int, default=90)
    ap.add_argument("--no-demo", action="store_true")
    ap.add_argument("--follow", action="store_true")
    a = ap.parse_args()
    unit = Unit(a.host)
    cmd, args = a.command, a.args

    if cmd == "status":
        print(json.dumps(unit.get_json("/status"), indent=1))
    elif cmd == "express":
        print(unit.post(f"/express?name={args[0]}"))
    elif cmd == "look":
        print(unit.post(f"/look?dir={args[0]}&ms={a.ms}"))
    elif cmd == "say":
        print(unit.post("/say", " ".join(args).encode()))
    elif cmd == "demo":
        print(unit.post(f"/demo?on={0 if args and args[0] == 'off' else 1}"))
    elif cmd == "rotate":
        print(unit.post(f"/rotate?deg={args[0]}"))
    elif cmd == "touches":
        print(json.dumps(unit.get_json("/touches")))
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
        path = pathlib.Path(args[0]) if args else ROOT / "build" / "XiaomanHID.bin"
        want = elf_sha() if not args else None
        t = time.time()
        print(unit.post("/ota", path.read_bytes(), timeout=120), f"({path.stat().st_size // 1024} KB, {time.time() - t:.0f} s)")
        status = unit.wait_back()
        print(f"running {status['elf_sha256']}" + ("" if want is None else
              " (the new build)" if want.startswith(status["elf_sha256"]) else f" NOT the new build {want}"))
        if want is not None and not want.startswith(status["elf_sha256"]):
            sys.exit(1)
    elif cmd == "face":
        path = pathlib.Path(args[0] if args else ROOT / "tools" / "face_bake" / "board" / "xiaoman.bin")
        t = time.time()
        print(unit.post("/face", path.read_bytes(), timeout=300), f"({time.time() - t:.0f} s)")
        print("her:", unit.wait_back()["her"])
    elif cmd == "restart":
        print(unit.post("/restart"))
        unit.wait_back()
    elif cmd == "measure":
        measure(unit, a.seconds, not a.no_demo)
    else:
        sys.exit(f"unknown command {cmd}")


if __name__ == "__main__":
    main()
