"""What a character's face pack (pack version 3, as bake_board.py writes it and the board loads it) holds and what the
board does with it, per layout: where its bytes go, which layers no state she can reach ever draws, how much of each
layer is always hidden under the layers drawn over it, how much of each state's layer repeats her calm one, and how
many pixels a whole frame makes the board visit. The numbers behind the asset pipeline's optimizing stage.

States she can reach, as face_view.c draws them: each expression with its own eyes, or her half-shut or shut lids (a
blink), or one eye half-shut (an eye opening or shutting with a change of expression); with its own mouth or a talking
one (talk_a, talk, surprised); with her calm skin under a fading blush.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\analyse_pack.py <name> [...]
Writes logs/pack_<name>.json and prints a summary.
"""

import json
import pathlib
import struct
import sys

import numpy as np
from PIL import Image

from render import decode_runs

HERE = pathlib.Path(__file__).parent
REPO = HERE.parents[1]
PANELS = {"face": (456, 280), "talk": (456, 280), "portrait": (280, 456)}
TALKING = ("talk_a", "talk", "surprised")
OPAQUE = 250        # the composer copies a pixel this opaque without blending: it hides what is under it
SAME_RGB, SAME_A = 6, 8


def read_pack(path):
    data = path.read_bytes()
    magic, version, count = struct.unpack_from("<4sII", data)
    assert magic == b"XFAC" and version == 3, (magic, version)
    entry = struct.Struct("<32shhHHHhII")
    out = {}
    for i in range(count):
        name, x, y, w, h, fmt, depth, at, size = entry.unpack_from(data, 12 + i * entry.size)
        name = name.rstrip(b"\0").decode()
        blob = data[at:at + size]
        if fmt == 2:
            out[name] = {"text": blob.decode()}
            continue
        if fmt == 3:
            rgb, a = decode_runs(blob, w, h)
        else:
            rgb = np.frombuffer(blob[:w * h * 2], "<u2").reshape(h, w)
            a = np.frombuffer(blob[w * h * 2:], np.uint8).reshape(h, w) if fmt == 1 else np.full((h, w), 255, np.uint8)
        out[name] = {"x": x, "y": y, "w": w, "h": h, "fmt": fmt, "depth": depth / 1000, "bytes": size, "rgb": rgb, "a": a}
    return out


def expressions(pack):
    ex = {}
    for line in pack["expressions"]["text"].split("\n"):
        f = line.split()
        if len(f) >= 7:
            ex[f[0]] = {"eyeL": f[1], "eyeR": f[2], "brows": f[3], "mouth": f[4], "face": f[5]}
    return ex


def items(pack, layout, eyes, brows, mouth, face):
    """The layers of one state, back to front, as face_layers.c's items_of draws them."""
    get = lambda k: f"{layout}/{k}" if f"{layout}/{k}" in pack else None
    out = [get("back"), get("body"), get("face")]
    if face != "calm":
        out += [get(f"face_{face}"), get("nose")]
        out.append(get(f"nose_{face}"))
    else:
        out.append(get("nose"))
    for side, seed in zip("LR", eyes):
        white = get(f"eyewhite_{seed}_{side}")
        out.append(white)
        if white:
            out.append(get(f"iris_{seed}_{side}"))
    out += [get(f"eyelash_{seed}_{side}") for side, seed in zip("LR", eyes)]
    out += [get(f"brow_{brows}_{side}") for side in "LR"]
    out += [get(f"mouth_{mouth}"), get("front_hair"), get("headwear")]
    return [k for k in out if k]


def states(pack, layout):
    seen = set()
    for e in expressions(pack).values():
        own = (e["eyeL"], e["eyeR"])
        for eyes in (own, ("sleepy", "sleepy"), ("closed", "closed"), ("sleepy", own[1]), (own[0], "sleepy")):
            for mouth in (e["mouth"],) + TALKING:
                for face in {e["face"], "calm"}:
                    key = (eyes, e["brows"], mouth, face)
                    if key not in seen:
                        seen.add(key)
                        yield items(pack, layout, *key)


def on_panel(img, size, margin):
    """A layer's alpha placed on the panel (with a margin round it), as a bool mask of what it covers."""
    m = np.zeros((size[1] + 2 * margin, size[0] + 2 * margin), bool)
    x, y = img["x"] + margin, img["y"] + margin
    x0, y0 = max(x, 0), max(y, 0)
    x1, y1 = min(x + img["w"], m.shape[1]), min(y + img["h"], m.shape[0])
    if x1 > x0 and y1 > y0:
        m[y0:y1, x0:x1] = img["a"][y0 - y:y1 - y, x0 - x:x1 - x] >= OPAQUE
    return m


def erode(m, r):
    """What stays covered when what covers it moves by up to r px either way (a turn moves layers by their depth)."""
    out = m.copy()
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            out &= np.roll(np.roll(m, dy, 0), dx, 1)
    return out


def analyse(name):
    pack = read_pack(HERE / "board" / f"{name}.bin")
    report = {}
    for layout, size in PANELS.items():
        meta = dict(l.split(" ", 1) for l in pack[f"{layout}/meta"]["text"].strip().split("\n"))
        turn = float(meta["turn"])
        imgs = {k: v for k, v in pack.items() if k.startswith(layout + "/") and "a" in v}
        all_states = list(states(pack, layout))
        used = set(k for s in all_states for k in s)
        margin = int(np.ceil(turn)) + 2
        # The relative move of two layers in a turn is the turn times their depths' difference; a gaze moves an iris
        # by a fifth of its eye white
        r = int(np.ceil(turn * 1.35)) + 1
        visible = {k: np.zeros_like(on_panel(imgs[k], size, margin)) for k in used}
        for s in all_states:
            cover = np.zeros((size[1] + 2 * margin, size[0] + 2 * margin), bool)
            for k in reversed(s):
                img = imgs[k]
                mine = np.zeros_like(cover)
                x, y = img["x"] + margin, img["y"] + margin
                x0, y0 = max(x, 0), max(y, 0)
                x1, y1 = min(x + img["w"], cover.shape[1]), min(y + img["h"], cover.shape[0])
                if x1 > x0 and y1 > y0:
                    mine[y0:y1, x0:x1] = img["a"][y0 - y:y1 - y, x0 - x:x1 - x] > 2
                visible[k] |= mine & ~erode(cover, r)
                cover |= on_panel(img, size, margin)
        layers = {}
        for k, img in imgs.items():
            short = k.split("/", 1)[1]
            px = int((img["a"] > 2).sum())
            row = {"bytes": img["bytes"], "box_px": img["w"] * img["h"], "px": px, "used": k in used}
            if k in used:
                row["seen_px"] = int(visible[k].sum())
            # Repeats: a state's layer against her calm one of the same part, where both have pixels
            parts = short.split("_")
            if len(parts) >= 2 and parts[0] in ("eyewhite", "iris", "eyelash", "brow", "mouth") and parts[1] != "calm":
                calm_key = f"{layout}/" + "_".join([parts[0], "calm"] + parts[2:])
                if calm_key in imgs:
                    c = imgs[calm_key]
                    W, H = size[0] + 2 * margin, size[1] + 2 * margin
                    def full(i):
                        rgb = np.zeros((H, W), np.int32); a = np.zeros((H, W), np.int32)
                        x, y = i["x"] + margin, i["y"] + margin
                        x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + i["w"], W), min(y + i["h"], H)
                        rgb[y0:y1, x0:x1] = i["rgb"][y0 - y:y1 - y, x0 - x:x1 - x]
                        a[y0:y1, x0:x1] = i["a"][y0 - y:y1 - y, x0 - x:x1 - x]
                        return rgb, a
                    (sr, sa), (cr, ca) = full(img), full(c)
                    chan = lambda v: np.stack([(v >> 11) & 31, (v >> 5) & 63, v & 31], -1) * np.array([8, 4, 8])
                    same = (np.abs(sa - ca) <= SAME_A) & ((sa <= 2) | (np.abs(chan(sr) - chan(cr)).max(-1) <= SAME_RGB))
                    row["same_as_calm_px"] = int((same & (sa > 2)).sum())
            layers[short] = row
        calm = items(pack, layout, ("calm", "calm"), "calm", "calm", "calm")
        visited = sum(min(imgs[k]["w"], size[0]) * imgs[k]["h"] for k in calm)
        report[layout] = {"turn_px": turn, "states": len(all_states), "bytes": sum(v["bytes"] for v in imgs.values()),
                          "frame_px_visited": visited, "panel_px": size[0] * size[1], "layers": layers}
    return report


def summary(name, report):
    total = sum(r["bytes"] for r in report.values())
    print(f"{name}: {total / 1e6:.2f} MB in {len(report)} layouts")
    for layout, r in report.items():
        L = r["layers"]
        groups = {}
        for k, v in L.items():
            g = k.split("_")[0]
            groups[g] = groups.get(g, 0) + v["bytes"]
        unused = [k for k, v in L.items() if not v["used"]]
        hidden = sum(v["px"] - v.get("seen_px", 0) for v in L.values() if v["used"])
        px = sum(v["px"] for v in L.values() if v["used"])
        boxes = sum(v["box_px"] for v in L.values())
        same = sum(v.get("same_as_calm_px", 0) for v in L.values())
        state_px = sum(v["px"] for k, v in L.items() if "same_as_calm_px" in v)
        print(f"  {layout}: {r['bytes'] / 1e6:.2f} MB, {len(L)} layers, {r['states']} states")
        print("    bytes by part: " + ", ".join(f"{g} {b / 1e3:.0f} KB" for g, b in sorted(groups.items(), key=lambda x: -x[1])))
        print(f"    never drawn: {len(unused)} layers, {sum(L[k]['bytes'] for k in unused) / 1e3:.0f} KB ({', '.join(unused)})")
        print(f"    box pixels with nothing in them: {100 * (1 - sum(v['px'] for v in L.values()) / boxes):.0f}%")
        print(f"    pixels always hidden under the layers over them: {100 * hidden / px:.0f}% of the drawn layers' pixels")
        print(f"    states' eye, brow and mouth pixels the same as her calm ones: {100 * same / max(state_px, 1):.0f}%")
        print(f"    a whole calm frame visits {r['frame_px_visited'] / r['panel_px']:.1f} times the panel's pixels")
        worst = sorted(((v["px"] - v.get("seen_px", 0), k) for k, v in L.items() if v["used"]), reverse=True)[:5]
        print("    most hidden: " + ", ".join(f"{k} {100 * h / max(L[k]['px'], 1):.0f}%" for h, k in worst))


def main():
    for name in sys.argv[1:]:
        report = analyse(name)
        (REPO / "logs" / f"pack_{name}.json").write_text(json.dumps(report, indent=1), encoding="utf-8")
        summary(name, report)


if __name__ == "__main__":
    main()
