"""Her faces' life cycle, checked on the computer with the board's clock (animate.Sim): every change from one expression
to another, held, then followed until it settles. Each 10 ms it checks that every layer the frame names is in her pack
(a missing one is silently not drawn), that a blink only shuts an open eye, that her blush skins come and go whole, and
at the end that a moment settled where her animation says, with her blush the face's own. Prints what fails; draws the
changes into and out of the faces with a skin of their own, frame by frame, into logs/lifecycle_<name>.png.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\lifecycle.py <name> [--layout portrait]
"""

import pathlib
import sys

import numpy as np
from PIL import Image, ImageDraw

from animate import Sim

HERE = pathlib.Path(__file__).parent
REPO = HERE.parents[1]
HOLD_MS, FOLLOW_MS = 1500, 3000
SHEET_MS = (0, 50, 100, 150, 250, 400)
BLINK_AT = (30, 500, 2200)     # ms into a change when a blink falls due: mid-change, on the face, on where it settles


def missing(sim, f):
    """The layers a frame names that her pack has not."""
    has = lambda k: sim.board.layer(k) is not None
    out = []
    for i, s in enumerate("LR"):
        e = f["eye" + s]
        if not has(f"eyelash_{e}_{s}"):
            out.append(f"eyelash_{e}_{s}")
        if has(f"iris_{e}_{s}") and not has(f"eyewhite_{e}_{s}"):
            out.append(f"eyewhite_{e}_{s}")
        if not has(f"brow_{f['brows']}_{s}"):
            out.append(f"brow_{f['brows']}_{s}")
    if f["mouth"] and not has(f"mouth_{f['mouth']}"):
        out.append(f"mouth_{f['mouth']}")
    for skin, opa in ((f["face"], f["face_opa"]), (f["under"], f["under_opa"])):
        if skin and skin != "calm" and opa > 0 and not has(f"face_{skin}"):
            out.append(f"face_{skin}")
    return out


def check(name, layout):
    pack = HERE / "board" / f"{name}.bin"
    names = list(Sim(pack, layout, 1).ex)
    faults, sheet = [], []
    for a in names:
        for b in names:
            if a == b:
                continue
            sim = Sim(pack, layout, 7)
            sim.express(a)
            sim.step(HOLD_MS)
            sim.express(b)
            draw = "calm" not in (sim.ex[a]["face"], sim.ex[b]["face"]) or b in ("kiss", "sultry", "flushed", "disgust") \
                and a == "neutral"
            frames = []
            for t in range(0, FOLLOW_MS, 10):
                f = sim.frame()
                for k in missing(sim, f):
                    faults.append(f"{a} > {b} at {t} ms: no {k}")
                for i, s in enumerate("LR"):
                    own = sim.shown["eye" + s]
                    if sim.blink_step < sim.blink_steps and f["eye" + s] != own and not sim.iris(own, i) \
                            and not sim.passing[i]:
                        faults.append(f"{a} > {b} at {t} ms: a blink over her shut {s} eye ({own})")
                if f["face_opa"] + f["under_opa"] > 1.001:
                    faults.append(f"{a} > {b} at {t} ms: blush over 1 ({f['under']} {f['under_opa']:.2f} + "
                                  f"{f['face']} {f['face_opa']:.2f})")
                if draw and t in SHEET_MS:
                    frames.append(sim.board.draw(f))
                if t in BLINK_AT and not (draw and t < SHEET_MS[-1]):     # not over the frames drawn
                    sim.next_blink = sim.now + 10       # a blink due: the board decides whether she blinks
                sim.step(10)
            # where she rests: the face before (neutral), then each face's settled one, if it has one
            rest = sim.first
            for e in (a, b):
                rest = sim.settled(sim.ex[e]) or rest
            want = rest if b in sim.moments else sim.ex[b]
            if sim.shown["name"] != want["name"]:
                faults.append(f"{a} > {b}: settled on {sim.shown['name']}, not {want['name']}")
            f = sim.frame()
            skin = sim.shown["face"]
            if (skin == "calm" and f["face_opa"] != 0) or (skin != "calm" and (f["face"], f["face_opa"]) != (skin, 1)) \
                    or f["under"] is not None:
                faults.append(f"{a} > {b}: her blush ended as {f['face']} {f['face_opa']:.2f}, under {f['under']}")
            if frames:
                sheet.append((f"{a} > {b}", frames))
    return len(names) * (len(names) - 1), faults, sheet


def main():
    name = sys.argv[1]
    layout = sys.argv[sys.argv.index("--layout") + 1] if "--layout" in sys.argv else "portrait"
    n, faults, sheet = check(name, layout)
    for f in faults[:40]:
        print(f)
    print(f"{name} {layout}: {n} changes followed {FOLLOW_MS} ms each, {len(faults)} faults")
    if sheet:
        w, h = sheet[0][1][0].size
        cw, ch = w // 2, h // 2
        out = Image.new("RGB", (160 + cw * len(SHEET_MS), (ch + 4) * len(sheet)), "white")
        d = ImageDraw.Draw(out)
        for r, (label, frames) in enumerate(sheet):
            d.text((4, r * (ch + 4) + ch // 2), label, fill="black")
            for c, im in enumerate(frames):
                out.paste(im.resize((cw, ch), Image.LANCZOS), (160 + c * cw, r * (ch + 4)))
        path = REPO / "logs" / f"lifecycle_{name}.png"
        out.save(path)
        print(f"changes between her skins, at {', '.join(map(str, SHEET_MS))} ms: {path}")


if __name__ == "__main__":
    main()
