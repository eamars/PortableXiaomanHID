"""The pipeline's check (ADR-007): every state she can reach and frames of every move between her expressions, drawn
from her design (render.Design) and from her baked pack as the board draws it (render.Board), in each layout, compared
pixel by pixel.

The frames: each expression at rest with her own eyes, a blink's lids, or one eye half-shut, with her own mouth or a
talking one, her blush whole or half faded; her looks; and for every pair of expressions, the frame of the change
(each iris and brow still at the old one's place, an eye that opens or shuts half-shut, her head and blush where they
were; one blush to another, the old one whole and the new one not yet) and the frame half way (glides, head and blush
half way).

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\compare.py <name> [--pack PATH] [--out NAME] [--tab5]
Writes logs/compare_<out or name>.json (every frame's numbers) and logs/compare_<out or name>.png (the frames that
differ most: design, board, difference), and prints a summary per layout and kind of frame.
"""

import json
import pathlib
import sys
import time

import numpy as np
from PIL import Image, ImageDraw

from render import Board, Design, difference, frame, pack_animation

HERE = pathlib.Path(__file__).parent
REPO = HERE.parents[1]
LAYOUTS = {"face": ("portrait", "face", "talk"), "tab5": ("tab5",)}
CLEAR = 24                                      # of 255: a pixel this different is clearly different


def anchor(board, kind, seed, side):
    """Where the board's glides measure a part from (face_layers_iris, face_layers_centre)."""
    img = board.layer(f"{kind}_{seed}_{side}")
    if img is None:
        return None
    return np.array([img["x"] + img["w"] / 2, img["y"] + img["h"] if kind == "iris" else img["y"] + img["h"] / 2])


def frames(board):
    """Every state her compiled animation (in the pack) can reach, and frames of every change."""
    anim = pack_animation(board.pack)
    ex = anim["expressions"]
    lids = {lid for lid, _ in anim["blink"]["once"] + anim["blink"]["twice"]}
    passing = anim["change"]["pass"][0]
    talking = {m for m in anim["talk"]["mouths"] if m}
    out = []
    for name, e in ex.items():
        own = (e["eyeL"], e["eyeR"])
        for eyes in {own, *((lid, lid) for lid in lids), (passing, own[1]), (own[0], passing)}:
            for mouth in {e["mouth"], *talking}:
                for blush in ({1.0, 0.5} if e["face"] != "calm" else {0.0}):
                    out.append(("rest", f"{name} eyes {'/'.join(eyes)} mouth {mouth} blush {blush}",
                                frame(e, eyeL=eyes[0], eyeR=eyes[1], mouth=mouth, face_opa=blush,
                                      dip=1 if eyes[0] == eyes[1] and eyes[0] in lids else 0)))
    glancing = next((e for e in ex.values() if e.get("glances")), ex[next(iter(ex))])
    for name, look in anim["looks"].items():
        out.append(("look", f"look {name}", frame(glancing, gaze=look["gaze"], turn=look["turn"])))
    for a, ea in ex.items():
        for b, eb in ex.items():
            if a == b:
                continue
            iris, brow, eyes = [[0, 0], [0, 0]], [[0, 0], [0, 0]], []
            for i, side in enumerate("LR"):
                o, n = anchor(board, "iris", ea["eye" + side], side), anchor(board, "iris", eb["eye" + side], side)
                if o is not None and n is not None:
                    iris[i] = list(o - n)
                eyes.append("sleepy" if (o is None) != (n is None) and ea["eye" + side] != eb["eye" + side]
                            else eb["eye" + side])
                o, n = anchor(board, "brow", ea["brows"], side), anchor(board, "brow", eb["brows"], side)
                if o is not None and n is not None and ea["brows"] != eb["brows"]:
                    brow[i] = list(o - n)
            blush_a = 1.0 if ea["face"] != "calm" else 0.0
            face = eb["face"] if eb["face"] != "calm" else ea["face"]
            if "calm" not in (ea["face"], eb["face"]) and ea["face"] != eb["face"]:
                # one blush to another: the new one fades in as the old one fades out
                cut, mid = dict(under=ea["face"], under_opa=1.0, face_opa=0.0), dict(under=ea["face"], under_opa=0.5,
                                                                                     face_opa=0.5)
            else:
                cut = dict(face_opa=blush_a)
                mid = dict(face_opa=(blush_a + (1.0 if eb["face"] != "calm" else 0.0)) / 2)
            out.append(("change", f"{a} > {b}, the cut",
                        frame(eb, eyeL=eyes[0], eyeR=eyes[1], iris=iris, brow=brow, turn=list(ea["turn"]),
                              face=face, **cut)))
            half = lambda v: [[x / 2 for x in p] for p in v]
            out.append(("change", f"{a} > {b}, half way",
                        frame(eb, iris=half(iris), brow=half(brow), face=face,
                              turn=[(p + q) / 2 for p, q in zip(ea["turn"], eb["turn"])], **mid)))
    return out


def main():
    args = sys.argv[1:]
    name = args[0]
    device = "tab5" if "--tab5" in args else "face"
    folder = HERE / "board" / ("tab5" if device == "tab5" else "")
    pack = pathlib.Path(args[args.index("--pack") + 1]) if "--pack" in args else folder / f"{name}.bin"
    out_name = args[args.index("--out") + 1] if "--out" in args else name + ("_tab5" if device == "tab5" else "")
    report, worst = {}, []
    t0 = time.time()
    for layout in LAYOUTS[device]:
        board, design = Board(pack, layout), Design(name, layout)
        rows = []
        for kind, label, f in frames(board):
            a, b = design.draw(f), board.draw(f)
            d = difference(a, b)
            row = {"kind": kind, "frame": label, "mean": round(float(d.mean()), 3),
                   "clear_pct": round(100 * float((d > CLEAR).mean()), 3), "p999": int(np.percentile(d, 99.9))}
            rows.append(row)
            worst.append((row["clear_pct"], layout, label, a, b, d))
            worst = sorted(worst, key=lambda w: -w[0])[:6]
        report[layout] = rows
        for kind in ("rest", "look", "change"):
            r = [x for x in rows if x["kind"] == kind]
            print(f"{layout:8s} {kind:6s} {len(r):4d} frames: mean difference {np.mean([x['mean'] for x in r]):5.2f}, "
                  f"clearly different {np.mean([x['clear_pct'] for x in r]):5.2f}% "
                  f"(worst {max(x['clear_pct'] for x in r):5.2f}%)")
    (REPO / "logs" / f"compare_{out_name}.json").write_text(json.dumps(report, indent=1), encoding="utf-8")
    W = max(w[3].width for w in worst)
    H = max(w[3].height for w in worst)
    sheet = Image.new("RGB", (3 * W, (H + 16) * len(worst)), "white")
    draw = ImageDraw.Draw(sheet)
    for i, (pct, layout, label, a, b, d) in enumerate(worst):
        y = i * (H + 16)
        draw.text((4, y + 2), f"{layout}: {label}: {pct:.2f}% clearly different (design | board | difference x4)",
                  fill="black")
        sheet.paste(a, (0, y + 16))
        sheet.paste(b, (W, y + 16))
        sheet.paste(Image.fromarray(np.clip(d * 4, 0, 255).astype(np.uint8)).convert("RGB"), (2 * W, y + 16))
    sheet.save(REPO / "logs" / f"compare_{out_name}.png")
    print(f"{sum(len(r) for r in report.values())} frames in {time.time() - t0:.0f} s")


if __name__ == "__main__":
    main()
