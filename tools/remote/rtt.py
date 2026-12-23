"""Her round trip (ADR-012): drive events into the unit, read how long she took to show each response, and tabulate.

usage (repo venv):
  venv\\Scripts\\python.exe tools\\remote\\rtt.py run [--host H] [--kinds tap,stroke,hold,knock,pickup,chat] [--n 5]
                                                 [--gap 15] [--label NAME] [--dark-note TEXT]
  venv\\Scripts\\python.exe tools\\remote\\rtt.py table logs/rtt_NAME.jsonl [more.jsonl ...]

run: one kind of event at a time, each repeated n times; it waits for her turn to end (its record in GET /rtt), then
`gap` seconds, before the next. Writes logs/rtt_<label>.jsonl (the unit's records, each with the kind driven) and
prints the table. table: the same table from files written before, side by side by label.

The unit's record (rtt.h), in ms from the event: begin (her turn started; events gather first, until none has come for 0.7 s), token
(her engine's first token), then for each thing she shows (think: the thinking face, face: her own, words: the bubble)
when it was asked for, applied on the screen's task, and first drawn. "first" in the table is the first frame of
anything she showed.
"""

import argparse
import json
import pathlib
import statistics
import sys
import time
import urllib.parse
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(pathlib.Path(__file__).parent))
import xh  # noqa: E402  (the unit's address, as the other tools find it)

# What each kind sends; touches land where her face is in either orientation's middle band
KINDS = {
    "tap": ("POST", "/touch?x=230&y=150", None),
    "stroke": ("POST", "/touch?x=180&y=150&to_x=280&to_y=150&ms=500", None),
    "hold": ("POST", "/touch?x=230&y=150&ms=900", None),
    "knock": ("POST", "/event?what=" + urllib.parse.quote("you were knocked on twice"), None),
    "pickup": ("POST", "/event?what=" + urllib.parse.quote("you were picked up"), None),
    "chat": ("POST", "/chat", "A quick test of how fast you react: answer in a few words."),
}
# Besides KINDS: "overlap", a tap and a second while her answer to the first is on its way; "double", two taps 50 ms
# apart (from dark: the first only lights the screen, the second is answered while it is still lighting)
# From a dark screen a touch only lights it and starts no turn (ADR-012): these have nothing to time there
DARK_SILENT = {"tap", "stroke", "hold", "overlap"}


def request(host, method, path, body=None, timeout=30):
    data = body.encode("utf-8") if isinstance(body, str) else body
    req = urllib.request.Request(f"http://{host}{path}", data=data, method=method)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read(), dict(r.headers)


def records(host, frm):
    body, headers = request(host, "GET", f"/rtt?from={frm}")
    lines = [json.loads(l) for l in body.decode("utf-8").splitlines() if l.strip()]
    return lines, int(headers.get("X-Rtt-Next", frm))


def screen(host):
    body, _ = request(host, "GET", "/status")
    return json.loads(body)["screen"]


def wait_for(host, when):
    """Until the screen is in the state asked: dimming, dark, or edge (the moment it goes dark, seen within 50 ms)"""
    want = "dimming" if when == "edge" else when
    deadline = time.time() + 3700
    while screen(host)["state"] != want:
        if time.time() > deadline:
            sys.exit(f"the screen did not reach {want}")
        time.sleep(0.5)
    if when == "edge":
        while screen(host)["state"] != "dark":
            time.sleep(0.05)


def first_frame(r):
    frames = [r[s]["frame"] for s in ("think", "face", "words") if r[s]["frame"] >= 0]
    return min(frames) if frames else -1


def run(args):
    silent = DARK_SILENT & set(args.kinds.split(","))
    if args.when in ("dark", "edge") and silent:
        sys.exit(f"--when {args.when}: a touch on a dark screen only lights it and starts no turn, so "
                 f"{', '.join(sorted(silent))} has nothing to time; use double for a touch from dark")
    host = args.host or xh.default_host("face")
    _, nxt = records(host, 0)
    out = ROOT / "logs" / f"rtt_{args.label}.jsonl"
    out.parent.mkdir(exist_ok=True)
    got = []
    with out.open("w", encoding="utf-8") as f:
        for kind in args.kinds.split(","):
            # "overlap": a tap, and a second one while her answer to the first is on its way (5 s later: long past
            # the gathering, so it is a turn of its own)
            sends = [("tap", 0), ("tap", 5)] if kind == "overlap" else [("tap", 0), ("tap", 0.05)] if kind == "double" \
                else [(kind, 0)]
            expect = 1 if kind == "double" else len(sends)      # two taps within the gathering: one turn
            for i in range(args.n):
                if args.when != "any":
                    wait_for(host, args.when)
                for j, (k, after) in enumerate(sends):
                    time.sleep(after)
                    method, path, body = KINDS[k]
                    request(host, method, path, body)
                recs, deadline = [], time.time() + 240
                while time.time() < deadline and len(recs) < expect:
                    time.sleep(1)
                    lines, _ = records(host, nxt)
                    for line in lines[:expect - len(recs)]:
                        recs.append(line)
                        nxt = line["n"] + 1
                recs += [{"n": -1}] * (expect - len(recs))
                for j, rec in enumerate(recs):
                    rec.update({"kind": kind + (str(j + 1) if expect > 1 else ""), "label": args.label,
                                "when": args.when})
                    f.write(json.dumps(rec, ensure_ascii=False) + "\n")
                    f.flush()
                    got.append(rec)
                    print(f"{rec['kind']} {i + 1}/{args.n}: " +
                          (f"first shown {first_frame(rec)} ms, turn ended {rec['end']} ms" if rec["n"] >= 0
                           else "no turn in 240 s"))
                time.sleep(args.gap)
    print()
    table(got)
    print(f"\n{out}")


def table(recs):
    cols = [("begin", lambda r: r["begin"]), ("token", lambda r: r["token"]),
            ("think", lambda r: r["think"]["frame"]), ("face", lambda r: r["face"]["frame"]),
            ("words", lambda r: r["words"]["frame"]), ("first", first_frame), ("end", lambda r: r["end"])]
    groups = {}
    for r in recs:
        if r.get("n", -1) >= 0:
            groups.setdefault((r.get("label", ""), r["kind"], "dark" if r["dark"] else "lit"), []).append(r)
    print(f"{'label':<18}{'kind':<8}{'screen':<7}{'n':>3}  " + "".join(f"{c:>15}" for c, _ in cols))
    print(f"{'':<38}" + "".join(f"{'median / max':>15}" for _ in cols))
    for (label, kind, screen), rs in sorted(groups.items()):
        cells = []
        for _, get in cols:
            v = [get(r) for r in rs if get(r) >= 0]
            cells.append(f"{int(statistics.median(v)):>7} /{max(v):>6}" if v else f"{'-':>15}")
        print(f"{label:<18}{kind:<8}{screen:<7}{len(rs):>3}  " + "".join(f"{c:>15}" for c in cells))
    print("\nms from the event (a chat message: from its arrival). begin: her turn starts (events gather "
          "first: 0.7 s of quiet); token: her engine's first token; think/face/words: first frame showing the thinking face, her "
          "own face, her words; first: the first of them; end: her turn ends. Medians and maxima over the turns "
          "that showed it.")


def main():
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--host")
    r.add_argument("--kinds", default="tap,stroke,hold,knock,pickup,chat")
    r.add_argument("--n", type=int, default=5)
    r.add_argument("--gap", type=float, default=15)
    r.add_argument("--label", default="run")
    r.add_argument("--when", default="any", choices=["any", "dimming", "dark", "edge"],
                   help="send each event once the screen is dimming, dark, or the moment it goes dark")
    t = sub.add_parser("table")
    t.add_argument("files", nargs="+")
    args = p.parse_args()
    if args.cmd == "run":
        run(args)
    else:
        recs = []
        for f in args.files:
            recs += [json.loads(l) for l in pathlib.Path(f).read_text(encoding="utf-8").splitlines() if l.strip()]
        table(recs)


if __name__ == "__main__":
    main()
