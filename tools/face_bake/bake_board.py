"""Bake one character's face for the board: her picture and every part, at the panel's pixels, in LVGL's formats.

For each layout of the screen (in landscape the face alone, or the face beside the speech bubble; in portrait one layout,
the face high enough for the bubble to fit below it) it writes the base picture the size of the screen (RGB565), and each part's states (RGB565 with an 8-bit alpha). A part is cut to the rectangle where
it differs from the base picture, so a state that only moves the irises is small, and the eyes open and the mouth's
smile, which are the base picture itself, are empty. Everything goes into one file, written to the board's `face`
partition (idf.py flash does it when the file is there; the remote control's /face upload does it over Wi-Fi).

The layouts are the mockup's (tools/face_mockup/index.html, LAYOUT): where the face's centre is on the baked canvas
and how large it is drawn on the panel.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\bake_board.py [name] [--preview]
Writes tools/face_bake/board/<name>.bin; --preview also writes a PNG of each layout with every part's rectangle.

The file, little-endian: "XFAC", version 2, the number of images (u32); then per image a 32-byte name ("<layout>/<region>/<state>"), x, y, w, h (u16 each, on the panel), format (u32: 0 RGB565,
1 RGB565 then the A8 plane) and where its pixels start and how many bytes they are (u32 each). Pixels start on 4 bytes.
"""

import json
import pathlib
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import animation
import touch_map
from bake import CHARACTERS, FEATHER, REFERENCE, SCALE, STATES, eyes, part_mask, picture

HERE = pathlib.Path(__file__).parent
OUT = HERE / "board"
LANDSCAPE, PORTRAIT = (456, 280), (280, 456)              # the panel as LVGL sees it after rotation
LAYOUTS = {"face": {"panel": LANDSCAPE, "cx": 450, "cy": 446, "s": .94},     # the mockup's layouts
           "talk": {"panel": LANDSCAPE, "cx": 352, "cy": 452, "s": .62},
           "portrait": {"panel": PORTRAIT, "cx": 450, "cy": 525, "s": .58}}
DIFF = 6            # a part's pixel counts as changed when it differs from the base by more than this (of 255)
FORMAT_RGB565, FORMAT_RGB565A8 = 0, 1


def rgb565(rgb):
    a = rgb.astype(np.uint16)
    return ((a[..., 0] >> 3) << 11) | ((a[..., 1] >> 2) << 5) | (a[..., 2] >> 3)


def place(img, k, t, mode, size):
    """The master picture scaled by k and moved by t, on a panel-sized picture."""
    scaled = img.resize((round(img.width * k), round(img.height * k)), Image.LANCZOS)
    panel = Image.new(mode, size, 0)
    panel.paste(scaled, (round(t[0]), round(t[1])))
    return panel


def bake(name, preview):
    reference = json.loads((CHARACTERS / REFERENCE / "face.json").read_text(encoding="utf-8"))
    folder = CHARACTERS / name
    face = json.loads((folder / "face.json").read_text(encoding="utf-8"))
    base = Image.open(folder / "base.png").convert("RGB")
    ref_mid, ref_dist = eyes(reference)
    mid, dist = eyes(face)
    f = SCALE * ref_dist / dist                          # master pixels to canvas pixels (bake.py)
    off = ref_mid * SCALE - mid * f

    # Every state's whole picture, in master pixels, and its part's mask, as bake.py makes them
    pictures = {}
    for region, box in face["regions"].items():
        x0, y0, x1, y1 = box
        for state in STATES[region]:
            whole = picture(folder, face, base, region, state)
            if whole is None:
                print(f"{name}: no edit for {region} '{state}'")
                continue
            mask = Image.new("L", base.size, 0)
            mask.paste(part_mask(base, whole, region, box, FEATHER * dist / ref_dist), (x0, y0))
            pictures[(region, state)] = (whole, mask)

    OUT.mkdir(parents=True, exist_ok=True)
    images = []                                          # (name, x, y, w, h, format, bytes)
    for layout, L in LAYOUTS.items():
        k = f * L["s"]                                   # panel = master * k + t
        size = L["panel"]
        t = (off - np.array([L["cx"], L["cy"]])) * L["s"] + np.array(size) / 2
        panel_base = np.asarray(place(base, k, t, "RGB", size))
        images.append((f"{layout}/base", 0, 0, size[0], size[1], FORMAT_RGB565,
                       rgb565(panel_base).astype("<u2").tobytes()))
        sheet = Image.fromarray(panel_base).convert("RGB") if preview else None

        for (region, state), (whole, mask) in pictures.items():
            rgb = np.asarray(place(whole, k, t, "RGB", size)).astype(np.int16)
            alpha = np.asarray(place(mask, k, t, "L", size))
            change = np.abs(rgb - panel_base.astype(np.int16)).max(axis=2) * (alpha / 255.0)
            ys, xs = np.nonzero(change > DIFF)
            if len(xs) == 0:
                continue
            # The changed rectangle, a pixel wider, on even pixels (the flush redraws even-aligned areas anyway)
            x0, y0 = max(0, (xs.min() - 1) & ~1), max(0, (ys.min() - 1) & ~1)
            x1, y1 = min(size[0], (xs.max() + 3) & ~1), min(size[1], (ys.max() + 3) & ~1)
            part = rgb[y0:y1, x0:x1].astype(np.uint8)
            a = alpha[y0:y1, x0:x1]
            images.append((f"{layout}/{region}/{state}", x0, y0, x1 - x0, y1 - y0, FORMAT_RGB565A8,
                           rgb565(part).astype("<u2").tobytes() + a.astype(np.uint8).tobytes()))
            if sheet is not None:
                ImageDraw.Draw(sheet).rectangle((x0, y0, x1 - 1, y1 - 1), outline=(255, 0, 0))
        if sheet is not None:
            sheet.save(OUT / f"{name}_{layout}.png")

    head = struct.pack("<4sII", b"XFAC", 2, len(images))
    entry = struct.Struct("<32sHHHHIII")
    at = len(head) + entry.size * len(images)
    entries, blobs = [], []
    for img_name, x, y, w, h, fmt, data in images:
        at = (at + 3) & ~3
        entries.append(entry.pack(img_name.encode(), x, y, w, h, fmt, at, len(data)))
        blobs.append((at, data))
        at += len(data)
    out = bytearray(at)
    out[:len(head)] = head
    out[len(head):len(head) + entry.size * len(images)] = b"".join(entries)
    for at, data in blobs:
        out[at:at + len(data)] = data
    path = OUT / f"{name}.bin"
    path.write_bytes(out)
    for layout in LAYOUTS:
        n = [i for i in images if i[0].startswith(layout + "/")]
        print(f"{name} {layout}: {len(n)} images, {sum(len(i[6]) for i in n) / 1024:.0f} KB")
    print(f"{name}: {len(out) / 1024 / 1024:.2f} MB in {path}")


# ---- A character with a layer set (make_layers.py): her layers, which the board composes -------------------------

FORMAT_TEXT, FORMAT_RUNS = 2, 3
# The composer's order of what it draws (face_layers.c, items_of), back to front, by the start of a layer's name
DRAW_ORDER = ("back", "body", "face", ("face_", "nose", "nose_"), "eyewhite_", "iris_", "eyelash_", "brow_", "mouth_",
              "front_hair", "headwear")
ALWAYS = ("body", "face", "headwear")    # drawn in every state, unmoved but by her head's turn: what may hide others
KEEP_WHOLE = ("eyewhite_", "iris_", "front_hair")  # stored whole: an eye white clips its iris, which glides; her bangs
                                                   # bend
OPAQUE, TURN_Y_SHARE = 250, 0.6          # face_layers.c: a pixel this opaque is copied, hiding what is under it


def draw_place(key):
    for i, p in enumerate(DRAW_ORDER):
        for q in (p if isinstance(p, tuple) else (p,)):
            if key == q or (q.endswith("_") and key.startswith(q)):
                return i
    raise ValueError(key)


def lround(v):
    return np.floor(np.abs(v) + 0.5) * np.sign(v)


def reach(d_a, d_b, t):
    """How far apart two layers moved by a turn (d_a, d_b: px for a full turn) can be, the turn reaching t: whole
    pixels, as the board rounds each, and one more for any difference in rounding."""
    u = np.linspace(-t, t, 4001)
    return int(np.abs(lround(u * d_a) - lround(u * d_b)).max()) + 1


def eroded(mask, rx, ry):
    """Where mask holds over the whole box (2rx+1 by 2ry+1) around each pixel; outside it, nowhere."""
    m = np.pad(mask, ((ry + 1, ry), (rx + 1, rx))).astype(np.int32)
    c = m.cumsum(0).cumsum(1)
    h, w = mask.shape
    box = (c[2 * ry + 1:2 * ry + 1 + h, 2 * rx + 1:2 * rx + 1 + w] - c[:h, 2 * rx + 1:2 * rx + 1 + w]
           - c[2 * ry + 1:2 * ry + 1 + h, :w] + c[:h, :w])
    return box == (2 * rx + 1) * (2 * ry + 1)


def encode_runs(rgb, alpha):
    """A layer as runs of each row, the empty pixels not stored: a table of where each row's runs start (h + 1 32-bit
    offsets), then each run as its x and length (16 bits each, the length's top bit set if it is soft), its RGB565,
    and for a soft one its alpha, padded to an even length. Solid runs (alpha 255) are copied whole by the board; a
    solid stretch shorter than SOLID_MIN between soft pixels, or a gap of one empty pixel, is kept in the soft run."""
    SOLID_MIN = 8
    h, w = alpha.shape
    rows, body = [], bytearray()
    for y in range(h):
        rows.append(len(body))
        a = alpha[y]
        kind = np.where(a == 0, 0, np.where(a == 255, 2, 1))    # 0 empty, 1 soft, 2 solid
        edges = np.concatenate(([0], np.flatnonzero(np.diff(kind)) + 1, [w]))
        runs = [[int(kind[e0]), int(e0), int(e1)] for e0, e1 in zip(edges[:-1], edges[1:])]   # [kind, start, end]
        # A one-pixel gap between stored pixels, and a short solid stretch next to a soft one, become soft
        for i, r in enumerate(runs):
            inside = 0 < i < len(runs) - 1
            if r[0] == 0 and inside and r[2] - r[1] == 1:
                r[0] = 1
            elif r[0] == 2 and r[2] - r[1] < SOLID_MIN and any(
                    0 <= j < len(runs) and runs[j][0] == 1 for j in (i - 1, i + 1)):
                r[0] = 1
        merged = []
        for r in runs:
            if merged and merged[-1][0] == r[0] and merged[-1][2] == r[1]:
                merged[-1][2] = r[2]
            else:
                merged.append(list(r))
        for kind_, x0, x1 in merged:
            if kind_ == 0:
                continue
            n = x1 - x0
            body += struct.pack("<HH", x0, n | (0x8000 if kind_ == 1 else 0))
            body += rgb[y, x0:x1].astype("<u2").tobytes()
            if kind_ == 1:
                body += a[x0:x1].tobytes() + (b"\0" if n & 1 else b"")
    rows.append(len(body))
    table = 4 * (h + 1)
    return np.array(rows, "<u4").__add__(table).astype("<u4").tobytes() + bytes(body)
BACK = {"back_hair", "ears", "earwear"}       # behind her face, turning with her head
BODY = {"rest", "neck", "topwear", "neckwear", "objects"}   # behind her face, still
HEAD = ("ears", "earwear", "headwear")       # what makes her head's width: kept on the panel where it can be


def cut_edges(spec, folder):
    """The sides of her picture where it is cut (a layer reaches that side of the set with solid pixels): her hair or
    clothes end there, so the panel must not show that side."""
    L = spec["layers"]
    x0, y0 = min(v[0] for v in L.values()), min(v[1] for v in L.values())
    x1, y1 = max(v[0] + v[2] for v in L.values()), max(v[1] + v[3] for v in L.values())
    cut = set()
    for key, (x, y, w, h) in L.items():
        sides = {"left": (x == x0, lambda a: a[:, 0]), "right": (x + w == x1, lambda a: a[:, -1]),
                 "top": (y == y0, lambda a: a[0]), "bottom": (y + h == y1, lambda a: a[-1])}
        if any(hit for hit, _ in sides.values()):
            a = np.asarray(Image.open(folder / f"{key}.png"))[..., 3]
            cut |= {side for side, (hit, edge) in sides.items() if hit and (edge(a) > 128).sum() >= 8}
    return (x0, y0, x1, y1), cut


def fit(spec, folder, f, off, layouts):
    """Her own size and place for one orientation's layouts (they share it: the board moves between them by the layouts'
    own numbers): her eyes where Xiaoman's are (f, off), made smaller if her head is wider than a layout's panel (then
    her head centred), and larger and moved where a cut side of her picture would show. Returns f and off, for
    canvas = layer * f + off."""
    L = spec["layers"]
    (px0, py0, px1, py1), cut = cut_edges(spec, folder)
    head = [q for q in HEAD if q in L]
    hx0 = min(L[q][0] for q in head) if head else px0
    hx1 = max(L[q][0] + L[q][2] for q in head) if head else px1
    mid = eye_frame(spec)[0]
    eyes = mid * f + off                                 # where her eyes are on the canvas
    widest = max(layouts, key=lambda l: l["s"] / l["panel"][0])
    g = min(f, widest["panel"][0] / (widest["s"] * (hx1 - hx0)))
    for _ in range(100):
        off = eyes - mid * g
        if g < f:
            off[0] = widest["cx"] - (hx0 + hx1) / 2 * g  # her head in the middle of the panel
        # Each cut side off the panel by what a turn moves her picture: an interval of off per axis
        lo, hi = np.array([-np.inf, -np.inf]), np.array([np.inf, np.inf])
        for l in layouts:
            s, c, size = l["s"], np.array([l["cx"], l["cy"]]), np.array(l["panel"])
            b = abs(spec["depth"]["back_hair"]) * spec["turn_px"] * g * s + 1
            # panel = (layer * g + off - c) * s + size / 2
            for axis, (side0, side1, p0, p1) in enumerate((("left", "right", px0, px1), ("top", "bottom", py0, py1))):
                if side0 in cut:
                    hi[axis] = min(hi[axis], (-b - size[axis] / 2) / s + c[axis] - p0 * g)
                if side1 in cut:
                    lo[axis] = max(lo[axis], (size[axis] + b - size[axis] / 2) / s + c[axis] - p1 * g)
        if (lo <= hi).all():
            return g, np.minimum(np.maximum(off, lo), hi)
        g *= 1.01                                        # her picture too small to hide its cut sides: larger
    raise ValueError("no size hides the cut sides of her picture")


def eye_frame(spec):
    """Where her eyes are on her layer set, as eyes() gives it for a face.json: the middle between them, their distance."""
    L = spec["layers"]
    (a0, a1, aw, ah), (b0, b1, bw, bh) = L["eyelash_calm_L"], L["eyelash_calm_R"]
    left, right = np.array([a0 + aw / 2, a1 + ah / 2]), np.array([b0 + bw / 2, b1 + bh / 2])
    return (left + right) / 2, np.linalg.norm(right - left)


def placements(name, spec):
    """Where her layer set goes on each layout's panel: panel px = layer px * k + t; how far a full turn moves a layer
    of depth 1 (turn, panel px); how far past the panel's edges a layer is kept (margin)."""
    folder = CHARACTERS / name / "layers"
    reference = json.loads((CHARACTERS / REFERENCE / "face.json").read_text(encoding="utf-8"))
    ref_mid, ref_dist = eyes(reference)
    mid, dist = eye_frame(spec)
    f = SCALE * ref_dist / dist                          # layer-set pixels to canvas pixels
    off = ref_mid * SCALE - mid * f
    own = {}                                             # her size and place per orientation
    for panel in {L["panel"] for L in LAYOUTS.values()}:
        group = [L for L in LAYOUTS.values() if L["panel"] == panel]
        own[panel] = fit(spec, folder, f, off, group)
    out = {}
    for layout, L in LAYOUTS.items():
        f_, off_ = own[L["panel"]]
        k = f_ * L["s"]
        t = (off_ - np.array([L["cx"], L["cy"]])) * L["s"] + np.array(L["panel"]) / 2
        turn = spec["turn_px"] * k
        out[layout] = {"panel": L["panel"], "k": k, "t": t, "turn": turn, "margin": int(np.ceil(turn)) + 2}
    return out


def bake_layers(name, preview):
    """Pack version 3: per layout, each layer at the panel's scale (RGB565 then A8), with its depth for the turn (the
    board composes her picture for the move between layouts too); where her eyes are and how far a full turn
    moves a layer (`<layout>/meta`); where on her each spot of the screen is, in words (`<layout>/touch`, touch_map.py);
    and her expressions as states of the layers (`expressions`). A layer may reach past
    the panel's edge by what a turn can move it, so x and y are signed."""
    folder = CHARACTERS / name / "layers"
    spec = json.loads((folder / "layers.json").read_text(encoding="utf-8"))
    place = placements(name, spec)
    anim = animation.load(name)
    missing = animation.check(anim, spec["layers"])
    if missing:
        raise SystemExit("Her layer set lacks what her animation uses:\n  " + "\n  ".join(missing))
    drawn = animation.drawn(anim)
    reach_x, reach_y = animation.turn_reach(anim)
    dead = sorted(k_ for k_ in spec["layers"] if k_.startswith(animation.STATE_LAYERS) and k_ not in drawn)
    if dead:
        print(f"{name}: no state draws {', '.join(dead)}: left out")
    depth_of = lambda key: spec["depth"].get(next((p for p in sorted(spec["depth"], key=len, reverse=True)
                                                   if key == p or key.startswith(p + "_")), ""), 0)
    order = {p: i for i, p in enumerate(spec["order"])}

    OUT.mkdir(parents=True, exist_ok=True)
    images = []                                          # (name, x, y, w, h, format, depth, bytes)
    for layout, L in LAYOUTS.items():
        size = L["panel"]
        k, t, turn, margin = (place[layout][q] for q in ("k", "t", "turn", "margin"))
        scaled = {}                                      # key: (x, y, RGBA) at the panel's scale, cut to the panel
        for key, (x, y, w, h) in spec["layers"].items():
            if key in dead:
                continue
            img = Image.open(folder / f"{key}.png").convert("RGBA")
            x0, y0 = x * k + t[0], y * k + t[1]
            # Resampled onto the panel's own pixel grid at its exact place and size: the whole panel pixels it covers,
            # each from the part of the layer under it (the layer padded so the edges sample nothing)
            px, py = int(np.floor(x0)), int(np.floor(y0))
            sw, sh = int(np.ceil(x0 + w * k)) - px, int(np.ceil(y0 + h * k)) - py
            pad = int(np.ceil(1 / k)) + 2
            padded = Image.new("RGBA", (w + 2 * pad, h + 2 * pad), (0, 0, 0, 0))
            padded.paste(img, (pad, pad))
            box = ((px - x0) / k + pad, (py - y0) / k + pad, (px + sw - x0) / k + pad, (py + sh - y0) / k + pad)
            a = np.asarray(padded.resize((sw, sh), Image.LANCZOS, box=box))
            cx0, cy0 = max(px, -margin), max(py, -margin)
            cx1, cy1 = min(px + sw, size[0] + margin), min(py + sh, size[1] + margin)
            if cx1 > cx0 and cy1 > cy0:
                scaled[key] = (cx0, cy0, a[cy0 - py:cy1 - py, cx0 - px:cx1 - px])

        # What turns with her head behind her face (her back hair, her ears) as one opaque picture, on black over all
        # she covers: at the panel's scale a turn moves these parts by under 2 px, so they move together, by the back
        # hair's depth. Her body, which does not turn, is one picture over it (none of her ears lies on her body)
        back = [k_ for k_ in spec["order"] if k_ in BACK and k_ in scaled]
        body = [k_ for k_ in spec["order"] if k_ in BODY and k_ in scaled]
        x0 = min(scaled[k_][0] for k_ in back + body); y0 = min(scaled[k_][1] for k_ in back + body)
        x1 = max(scaled[k_][0] + scaled[k_][2].shape[1] for k_ in back + body)
        y1 = max(scaled[k_][1] + scaled[k_][2].shape[0] for k_ in back + body)
        canvas = Image.new("RGBA", (x1 - x0, y1 - y0), (0, 0, 0, 255))
        for k_ in back:
            bx, by, a = scaled.pop(k_)
            canvas.alpha_composite(Image.fromarray(a), (bx - x0, by - y0))
        still = Image.new("RGBA", (x1 - x0, y1 - y0), (0, 0, 0, 0))
        for k_ in body:
            bx, by, a = scaled.pop(k_)
            still.alpha_composite(Image.fromarray(a), (bx - x0, by - y0))
        if body:
            scaled["body"] = (x0, y0, np.asarray(still))
        back_at = (x0, y0)
        scaled["back"] = (x0, y0, np.asarray(canvas))

        # A face state other than calm (a blush) only where it differs from her calm face, drawn over it
        for key in [k_ for k_ in scaled if k_.startswith("face_")]:
            def on_panel(entry):
                c = np.zeros((size[1] + 2 * margin, size[0] + 2 * margin, 4), np.uint8)
                ex, ey, ea = entry
                c[ey + margin:ey + margin + ea.shape[0], ex + margin:ex + margin + ea.shape[1]] = ea
                return c
            # Each seed's skin comes out of see-through a few levels off the calm one everywhere, so the state is
            # kept only where it differs clearly (the blush), fading out where it differs a little
            fa, ca = on_panel(scaled[key]), on_panel(scaled["face"])
            d = np.abs(fa[..., :3].astype(int) - ca[..., :3].astype(int)).max(axis=2)
            m = np.clip((d - 8) / 16, 0, 1)
            m = np.asarray(Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(2))) / 255
            fa = fa.copy()
            fa[..., 3] = (fa[..., 3] * m).astype(np.uint8)
            ys, xs = np.nonzero(fa[..., 3] > 2)
            scaled[key] = (xs.min() - margin, ys.min() - margin, fa[ys.min():ys.max() + 1, xs.min():xs.max() + 1])

        # What is never seen: a layer's pixels under a solid part of a layer drawn over it in every state, wherever her
        # head's turn moves the two apart (that part shrunk by how far). Her irises, eye whites and brows glide and
        # her bangs bend, so they are neither cut nor hide others
        depth = {k_: int(round((spec["depth"]["back_hair"] if k_ == "back" else depth_of(k_)) * 1000)) / 1000
                 for k_ in scaled}
        turn_px = float(f"{turn:.2f}")                   # as the meta says it
        W, H = size[0] + 2 * margin, size[1] + 2 * margin
        def on_canvas(k_):
            m = np.zeros((H, W), bool)
            ex, ey, ea = scaled[k_]
            m[ey + margin:ey + margin + ea.shape[0], ex + margin:ex + margin + ea.shape[1]] = ea[..., 3] >= OPAQUE
            return m
        solid = {k_: on_canvas(k_) for k_ in ALWAYS if k_ in scaled}
        cut_px = 0
        for key in list(scaled):
            if key.startswith(("eyewhite_", "iris_", "brow_", "front_hair")):
                continue
            hidden = np.zeros((H, W), bool)
            for f_, m in solid.items():
                if f_ != key and draw_place(f_) > draw_place(key):
                    rx = reach(depth[key] * turn_px, depth[f_] * turn_px, reach_x)
                    ry = reach(depth[key] * turn_px * TURN_Y_SHARE, depth[f_] * turn_px * TURN_Y_SHARE, reach_y)
                    hidden |= eroded(m, rx, ry)
            ex, ey, ea = scaled[key]
            gone = hidden[ey + margin:ey + margin + ea.shape[0], ex + margin:ex + margin + ea.shape[1]] & (ea[..., 3] > 2)
            if gone.any():
                ea = ea.copy()
                ea[gone, 3] = 0
                scaled[key] = (ex, ey, ea)
                cut_px += int(gone.sum())
        print(f"  {layout}: {cut_px} pixels never seen, left out")

        sheet = None
        if preview:                                      # her calm face on the panel, as the board draws it
            sheet = Image.new("RGBA", size, (0, 0, 0, 255))
            sheet.alpha_composite(canvas, (max(back_at[0], 0), max(back_at[1], 0)),
                                  (max(-back_at[0], 0), max(-back_at[1], 0)))
        # In the layer set's order; her body (made from her body's layers and her rest) where her rest is, behind her face
        for key, (cx0, cy0, a) in sorted(scaled.items(),
                                         key=lambda kv: order.get("rest" if kv[0] == "body" else kv[0].split("_")[0], 99)):
            ys, xs = np.nonzero(a[..., 3] > 2)
            if not len(xs):
                continue
            a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
            cx0, cy0 = cx0 + xs.min(), cy0 + ys.min()
            alpha = a[..., 3].copy()
            alpha[alpha <= 2] = 0
            colour = rgb565(a[..., :3]).astype("<u2")
            if key.startswith(KEEP_WHOLE):
                fmt, data = FORMAT_RGB565A8, colour.tobytes() + alpha.tobytes()
            else:
                fmt, data = FORMAT_RUNS, encode_runs(colour, alpha)
            images.append((f"{layout}/{key}", int(cx0), int(cy0), a.shape[1], a.shape[0], fmt,
                           int(round(depth[key] * 1000)), data))
            if sheet is not None and key != "back" and (key in order or key == "body" or key.endswith(("_calm", "_calm_L", "_calm_R"))):
                if key.startswith("iris_"):              # an iris shows only on its eye white
                    white = scaled.get(key.replace("iris_", "eyewhite_"))
                    if white is None:
                        continue
                    a = a.copy()
                    wx, wy, wa = white
                    m = np.zeros(a.shape[:2], np.uint8)
                    ox, oy = wx - cx0, wy - cy0
                    sx0, sy0 = max(ox, 0), max(oy, 0)
                    sx1, sy1 = min(ox + wa.shape[1], a.shape[1]), min(oy + wa.shape[0], a.shape[0])
                    if sx1 > sx0 and sy1 > sy0:
                        m[sy0:sy1, sx0:sx1] = wa[sy0 - oy:sy1 - oy, sx0 - ox:sx1 - ox, 3]
                    a[..., 3] = np.minimum(a[..., 3], m)
                layer = Image.new("RGBA", size, (0, 0, 0, 0))
                layer.paste(Image.fromarray(a), (int(cx0), int(cy0)))
                sheet.alpha_composite(layer)
        L_ = spec["layers"]
        ex = np.mean([(L_[s][0] + L_[s][2] / 2) for s in ("eyelash_calm_L", "eyelash_calm_R")]) * k + t[0]
        ey = np.mean([(L_[s][1] + L_[s][3] / 2) for s in ("eyelash_calm_L", "eyelash_calm_R")]) * k + t[1]
        meta = f"turn {turn:.2f}\neyes {ex:.0f} {ey:.0f}\n".encode()
        images.append((f"{layout}/meta", 0, 0, 0, 0, FORMAT_TEXT, 0, meta))
        # Where on her each spot of the screen is, in words, for a touch (ADR-008)
        places, cells = touch_map.grid(touch_map.words_map(folder, spec, place[layout]))
        images.append((f"{layout}/touch", 0, 0, 0, 0, FORMAT_TEXT, 0, touch_map.text(places, cells)))
        if preview:
            touch_map.picture(places, cells, size).save(OUT / f"{name}_{layout}_touch.png")
        if sheet is not None:
            sheet.convert("RGB").save(OUT / f"{name}_{layout}.png")
    # Her animation, compiled (ADR-007): her expressions, and how she blinks, looks, talks and changes
    for key, text in animation.compile_pack(anim).items():
        images.append((key, 0, 0, 0, 0, FORMAT_TEXT, 0, text.encode()))

    head = struct.pack("<4sII", b"XFAC", 3, len(images))
    entry = struct.Struct("<32shhHHHhII")
    at = len(head) + entry.size * len(images)
    entries, blobs = [], []
    for img_name, x, y, w, h, fmt, depth, data in images:
        assert len(img_name) < 32, img_name
        at = (at + 3) & ~3
        entries.append(entry.pack(img_name.encode(), x, y, w, h, fmt, depth, at, len(data)))
        blobs.append((at, data))
        at += len(data)
    out = bytearray(at)
    out[:len(head)] = head
    out[len(head):len(head) + entry.size * len(images)] = b"".join(entries)
    for at, data in blobs:
        out[at:at + len(data)] = data
    path = OUT / f"{name}.bin"
    path.write_bytes(out)
    for layout in LAYOUTS:
        n = [i for i in images if i[0].startswith(layout + "/")]
        print(f"{name} {layout}: {len(n)} images, {sum(len(i[7]) for i in n) / 1024:.0f} KB")
    print(f"{name}: {len(out) / 1024 / 1024:.2f} MB in {path}")


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    who = args[0] if args else REFERENCE
    if (CHARACTERS / who / "layers" / "layers.json").exists():
        bake_layers(who, "--preview" in sys.argv)
    else:
        bake(who, "--preview" in sys.argv)
