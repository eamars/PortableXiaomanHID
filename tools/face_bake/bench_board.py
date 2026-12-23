"""What composing her face costs on the unit, under one fixed workload: for 40 s she looks left, right, up and down and
changes expression, in real time, while the board logs its composing every 10 s (FaceLayers). Reports the frames
composed, their mean and longest time, weighted over the windows the workload covers. The unit must run the pack to
measure, with nobody touching her.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\bench_board.py [label] [--tab5]
Appends its numbers to logs/bench_board.jsonl.
"""

import json
import pathlib
import re
import sys
import time

HERE = pathlib.Path(__file__).parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "tools" / "remote"))
import xh  # noqa: E402

STEPS = [("look", "left"), ("express", "thinking"), ("look", "right"), ("express", "sad"), ("look", "up"),
         ("express", "surprised"), ("look", "down"), ("express", "shy"), ("express", "neutral")]
SECONDS, EVERY = 40, 0.8


def main():
    device = "tab5" if "--tab5" in sys.argv else "face"
    label = next((a for a in sys.argv[1:] if not a.startswith("--")), "")
    unit = xh.Unit(xh.default_host(device))
    unit.post("/express?name=neutral")
    time.sleep(11)                                       # past one stats window, so the workload's windows are its own
    start = int(unit.request("/log?from=999999999")[1]["X-Log-Next"])
    end = time.time() + SECONDS
    i = 0
    while time.time() < end:
        kind, what = STEPS[i % len(STEPS)]
        unit.post(f"/look?dir={what}&ms=700" if kind == "look" else f"/express?name={what}")
        i += 1
        time.sleep(EVERY)
    unit.post("/express?name=neutral")
    time.sleep(11)
    text = unit.request(f"/log?from={start}")[0].decode(errors="replace")
    stats = [json.loads(m) for m in re.findall(r"FaceLayers: (\{[^}]*\})", text)]
    stats = [s for s in stats if s["frames"] > 0]
    frames = sum(s["frames"] for s in stats)
    mean = sum(s["frames"] * s["compose_mean_ms"] for s in stats) / max(frames, 1)
    longest = max((s["compose_max_ms"] for s in stats), default=0)
    area = sum(s["frames"] * s["area_pct"] for s in stats) / max(frames, 1)
    row = {"device": device, "label": label, "windows": len(stats), "frames": frames, "compose_mean_ms": round(mean, 2),
           "compose_max_ms": longest, "area_pct": round(area, 1), "time": time.strftime("%Y-%m-%d %H:%M")}
    print(json.dumps(row))
    with (REPO / "logs" / "bench_board.jsonl").open("a", encoding="utf-8") as f:
        f.write(json.dumps(row) + "\n")


if __name__ == "__main__":
    main()
