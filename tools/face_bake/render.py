"""Her face drawn two ways, for the pipeline's check (ADR-007):

- `Design`: from her layer set (the design), at its own resolution, each part moved by its own depth, then scaled onto
  a layout's panel where the bake places her (bake_board.placements).
- `Board`: from her baked pack, as the board composes it: face_layers.c's order, clip, rounding and blend, pixel for
  pixel, in RGB565.

A frame is a dict: eyeL, eyeR, brows, mouth, face (seeds); face_opa (0 to 1: her blush over her calm skin); gaze [x, y]
(a share of the eye white); turn [x, y] (a share of a full turn); iris [[dx, dy], [dx, dy]] and brow (the same), panel px
each part is off its own place (the glides); dip (0 or 1: her blink's); outfit, accessory and look (her wardrobe's items,
ADR-013: None for her own outfit, nothing on her head, no makeup), wear_kind (the kind changing: "outfit", "accessory",
"makeup" or None), outfit_from, accessory_from and look_from (what she wore before it) and wear_new and wear_old (0 to 255: the new item's and the
old one's opacity through it, `wear_opa`). Both return an RGB image of the panel, each
colour as RGB565 expanded by shifts, as the unit's own screen grab gives it. On the Tab5's layout she is drawn over a
scene (make_scene.py), on the unit's over black.
"""

import json
import math
import pathlib
import struct

import numpy as np
from PIL import Image

import make_scene

HERE = pathlib.Path(__file__).parent
CHARACTERS = HERE / "characters"
TURN_Y_SHARE = 0.6          # face_layers.c
OPAQUE = 250                # face_layers.c: a pixel this opaque is copied, not blended
SIDES = "LR"


def frame(e, **kw):
    """A frame of one expression (a dict of seeds), at rest unless kw says otherwise."""
    f = {"eyeL": e["eyeL"], "eyeR": e["eyeR"], "brows": e["brows"], "mouth": e["mouth"], "face": e["face"],
         "face_opa": 1.0 if e["face"] != "calm" else 0.0, "gaze": [0, 0], "turn": list(e.get("turn", [0, 0])),
         "iris": [[0, 0], [0, 0]], "brow": [[0, 0], [0, 0]], "dip": 0, "under": None, "under_opa": 0.0,
         "outfit": None, "accessory": None, "outfit_from": None, "accessory_from": None, "wear_kind": None,
         "look": None, "look_from": None,
         "wear_new": 255, "wear_old": 0}
    f.update(kw)
    return f


def wear_opa(elapsed_ms, wear_ms):
    """Through a change of what she wears, elapsed_ms into its wear_ms: the new item's opacity and the old one's (0 to
    255), in whole numbers as her_face.c computes them. The new fades in over the old in the first half, the old fades
    out in the second, so nothing behind them shows through"""
    if elapsed_ms >= wear_ms:
        return 255, 0
    return min(255, elapsed_ms * 510 // wear_ms), min(255, (wear_ms - elapsed_ms) * 510 // wear_ms)


def expand(rgb565):
    """RGB565 to 8-bit RGB by shifts, as the unit's screen grab does."""
    v = rgb565.astype(np.uint32)
    return np.stack([(v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3], -1).astype(np.uint8)


def to565(rgb):
    rgb = rgb.astype(np.uint32)
    return ((rgb[..., 0] >> 3) << 11 | (rgb[..., 1] >> 2) << 5 | rgb[..., 2] >> 3).astype(np.uint16)


def lround(x):
    """C's lroundf: halves away from zero."""
    return int(math.copysign(math.floor(abs(x) + .5), x))


# ------------------------------------------------------------------------------------------------ the board's way
def read_pack(path):
    data = pathlib.Path(path).read_bytes()
    magic, version, count = struct.unpack_from("<4sII", data)
    assert magic == b"XFAC" and version in (3, 4), (magic, version)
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
            a = np.frombuffer(blob[w * h * 2:], np.uint8).reshape(h, w) if fmt == 1 else None
        out[name] = {"x": x, "y": y, "w": w, "h": h, "fmt": fmt, "depth": depth, "bytes": size, "rgb": rgb, "a": a}
    return out


def decode_runs(blob, w, h):
    """A layer stored as runs (bake_board.encode_runs) as whole rows: its RGB565 and alpha, 0 where nothing is stored."""
    rgb, a = np.zeros((h, w), np.uint16), np.zeros((h, w), np.uint8)
    rows = np.frombuffer(blob[:4 * (h + 1)], "<u4")
    for y in range(h):
        at = int(rows[y])
        while at < rows[y + 1]:
            x, n = struct.unpack_from("<HH", blob, at)
            soft, n = n >> 15, n & 0x7FFF
            rgb[y, x:x + n] = np.frombuffer(blob, "<u2", n, at + 4)
            at += 4 + 2 * n
            if soft:
                a[y, x:x + n] = np.frombuffer(blob, np.uint8, n, at)
                at += (n + 1) & ~1
            else:
                a[y, x:x + n] = 255
    return rgb, a


def pack_animation(pack):
    """Her compiled animation, as the board reads it from the pack."""
    import animation
    return animation.parse({k: pack[k]["text"] for k in ("expressions", "animation") if k in pack})


def pack_expressions(pack):
    return pack_animation(pack)["expressions"]


def blend(fg, bg, a):
    """face_layers.c's blend: the three channels of RGB565 at once, in 32 bits, alpha in fifths of 32."""
    mask = np.uint32(0x07E0F81F)
    a5 = (a.astype(np.uint32) + 4) >> 3
    f = (fg.astype(np.uint32) | (fg.astype(np.uint32) << 16)) & mask
    b = (bg.astype(np.uint32) | (bg.astype(np.uint32) << 16)) & mask
    r = ((((f - b) * a5) >> 5) + b) & mask
    return (r | (r >> 16)).astype(np.uint16)


def panel(layout, name):
    """A layout's size, and what is behind her on it: her scene as RGB565, or None for black."""
    import bake_board
    L = {k: v for d in bake_board.DEVICES.values() for k, v in d.items()}[layout]
    return tuple(L["panel"]), make_scene.rgb565_part(L["panel"], name) if L.get("scene") else None


class Board:
    def __init__(self, pack_path, layout):
        self.pack = read_pack(pack_path)
        self.layout = layout
        meta = dict(l.split(" ", 1) for l in self.pack[f"{layout}/meta"]["text"].strip().split("\n"))
        self.turn = float(meta["turn"])
        self.size, self.behind = panel(layout, self.pack["name"]["text"])
        dip = pack_animation(self.pack)["blink"]["dip"]
        self.dip_down, self.dip_in = dip.get("down", 0), dip.get("in", 0)
        lines = self.pack.get("wardrobe", {}).get("text", "").splitlines()
        self.own = next((l.split()[1].rstrip(":") for l in lines if l.split(":")[0].endswith(" own")), None)
        self.kinds = {l.split()[1].rstrip(":"): l.split()[0] for l in lines}     # item: outfit or accessory

    def layer(self, key):
        return self.pack.get(f"{self.layout}/{key}")

    def items(self, f):
        """face_layers.c's items_of: (image, dx, dy, opa, clip, clip_dx, clip_dy), back to front."""
        out = []

        def add(img, opa=255):
            if img is None:
                return None
            d = img["depth"] / 1000 * self.turn
            it = [img, lround(f["turn"][0] * d), lround(f["turn"][1] * d * TURN_Y_SHARE), opa, None, 0, 0]
            out.append(it)
            return it

        add(self.layer("back"))
        new, old, kind = f.get("wear_new", 255), f.get("wear_old", 0), f.get("wear_kind")
        if self.own is None:
            add(self.layer("body"))
        else:                                    # her wardrobe: the outfit she wears, over the one she wore while it changes
            outfit, before = f.get("outfit") or self.own, f.get("outfit_from")
            if kind == "outfit" and before is not None and old > 0:
                add(self.layer(f"body@{before}"), old)
            add(self.layer(f"body@{outfit}"), new if kind == "outfit" else 255)
        add(self.layer("face"))
        add(self.layer("nose"))
        for skin, o in ((f.get("under"), f.get("under_opa", 0)), (f["face"], f["face_opa"])):
            opa = lround(o * 255)
            if skin is not None and skin != "calm" and opa > 0:
                add(self.layer(f"face_{skin}"), opa)
        for i, side in enumerate(SIDES):
            seed = f["eye" + side]
            white = self.layer(f"eyewhite_{seed}_{side}")
            w = add(white)
            iris = self.layer(f"iris_{seed}_{side}")
            if white is not None and iris is not None:
                it = add(iris)
                inward = 1 if i == 0 else -1
                it[1] += lround((f["gaze"][0] + f["dip"] * self.dip_in * inward) * white["w"] + f["iris"][i][0])
                it[2] += lround(f["gaze"][1] * white["h"] + f["dip"] * self.dip_down * white["w"] + f["iris"][i][1])
                it[4], it[5], it[6] = white, w[1], w[2]
        for side in SIDES:
            add(self.layer(f"eyelash_{f['eye' + side]}_{side}"))
        for i, side in enumerate(SIDES):
            it = add(self.layer(f"brow_{f['brows']}_{side}"))
            if it is not None:
                it[1] += lround(f["brow"][i][0])
                it[2] += lround(f["brow"][i][1])
        look, was = f.get("look"), f.get("look_from")

        def mouth(look, opa):                    # her mouth as her makeup draws it, or her own
            if opa > 0:
                add((look and self.layer(f"mouth_{f['mouth']}@{look}")) or self.layer(f"mouth_{f['mouth']}"), opa)
        if kind == "makeup":
            mouth(was, old)
        mouth(look, new if kind == "makeup" else 255)
        add(self.layer("front_hair"))
        add(self.layer("headwear"))
        acc, before = f.get("accessory"), f.get("accessory_from")
        if kind == "accessory" and before is not None and old > 0:
            add(self.layer(f"headwear@{before}"), old)
        if acc is not None:
            add(self.layer(f"headwear@{acc}"), new if kind == "accessory" else 255)
        return out

    def draw(self, f):
        W, H = self.size
        fb = np.zeros((H, W), np.uint16) if self.behind is None else self.behind.copy()
        for img, dx, dy, opa, clip, cdx, cdy in self.items(f):
            ox, oy, w, h = img["x"] + dx, img["y"] + dy, img["w"], img["h"]
            x0, y0, x1, y1 = max(ox, 0), max(oy, 0), min(ox + w, W), min(oy + h, H)
            if x1 <= x0 or y1 <= y0:
                continue
            src = img["rgb"][y0 - oy:y1 - oy, x0 - ox:x1 - ox]
            dst = fb[y0:y1, x0:x1]
            if img["a"] is None:
                dst[...] = src if opa == 255 else blend(src, dst, np.full(src.shape, opa))
                continue
            a = img["a"][y0 - oy:y1 - oy, x0 - ox:x1 - ox].astype(np.uint32)
            if opa != 255:
                a = a * opa // 255
            if clip is not None:
                cx, cy = clip["x"] + cdx, clip["y"] + cdy
                c = np.zeros(a.shape, np.uint32)
                rows = np.zeros(a.shape[0], bool)          # a row outside the clip's rows is skipped whole
                ys = np.arange(y0, y1) - cy
                rows = (ys >= 0) & (ys < clip["h"])
                xs = np.arange(x0, x1) - cx
                cols = (xs >= 0) & (xs < clip["w"])
                ca = clip["a"]
                for r in np.nonzero(rows)[0]:
                    c[r, cols] = ca[ys[r], xs[cols]]
                a = a * c // 255
            cut = a >= OPAQUE
            mix = (a > 0) & ~cut
            out = dst.copy()
            out[cut] = src[cut]
            out[mix] = blend(src[mix], dst[mix], a[mix])
            dst[...] = out
        return Image.fromarray(expand(fb))


# ------------------------------------------------------------------------------------------------ the design's way
class Design:
    def __init__(self, name, layout):
        import animation
        import bake_board
        dip = animation.load(name)["blink"]["dip"]
        self.dip_down, self.dip_in = dip["down"], dip["in"]
        self.folder = CHARACTERS / name / "layers"
        self.spec = json.loads((self.folder / "layers.json").read_text(encoding="utf-8"))
        place = bake_board.placements(name, self.spec)[layout]
        self.k, self.t, self.turn_px = place["k"], place["t"], self.spec["turn_px"]
        self.size, self.behind = panel(layout, name)
        L = self.spec["layers"]
        pad = int(self.turn_px) + 4
        W, H = self.size                                 # the canvas covers her layers and the whole panel
        self.x0 = int(min(min(v[0] for v in L.values()), -self.t[0] / self.k)) - pad
        self.y0 = int(min(min(v[1] for v in L.values()), -self.t[1] / self.k)) - pad
        self.x1 = int(max(max(v[0] + v[2] for v in L.values()), (W - self.t[0]) / self.k)) + pad
        self.y1 = int(max(max(v[1] + v[3] for v in L.values()), (H - self.t[1]) / self.k)) + pad
        self.cache = {}
        self.wardrobe = bake_board.load_wardrobe(name)
        self.own = next((i for i, w in self.wardrobe.items() if w.get("own")), None)
        self.stills = {}

    BODY = ("neck", "topwear", "neckwear", "objects", "rest")    # bake_board.BODY: her outfit

    def worn(self, item):
        """A wardrobe item in the set's pixels (x, y, RGBA): an outfit as one still picture of its parts in the set's
        order (her own from her set), an accessory as what she wears on her head"""
        if item not in self.stills:
            w = self.wardrobe[item]
            folder, L = (self.folder, self.spec["layers"]) if w.get("own") else (w["folder"], w["layers"])
            keys = [k for k in self.spec["order"] if k in L and (k in self.BODY or w["kind"] == "accessory")]
            x0, y0 = min(L[k][0] for k in keys), min(L[k][1] for k in keys)
            x1, y1 = max(L[k][0] + L[k][2] for k in keys), max(L[k][1] + L[k][3] for k in keys)
            pic = Image.new("RGBA", (x1 - x0, y1 - y0), (0, 0, 0, 0))
            for k in keys:
                pic.alpha_composite(Image.open(folder / f"{k}.png").convert("RGBA"), (L[k][0] - x0, L[k][1] - y0))
            self.stills[item] = (x0, y0, pic)
        return self.stills[item]

    def look_layer(self, look, key):
        """A look of makeup's layer (x, y, RGBA) in the set's pixels; None for no look or none of this layer (her own
        then shows)"""
        if look is None or key not in self.wardrobe[look]["layers"]:
            return None
        if (look, key) not in self.stills:
            x, y, _, _ = self.wardrobe[look]["layers"][key]
            self.stills[(look, key)] = (x, y, Image.open(self.wardrobe[look]["folder"] / f"{key}.png").convert("RGBA"))
        return self.stills[(look, key)]

    def get(self, key):
        if key not in self.spec["layers"]:
            return None
        if key not in self.cache:
            self.cache[key] = Image.open(self.folder / f"{key}.png").convert("RGBA")
        return self.cache[key]

    def depth(self, key):
        d = self.spec["depth"]
        return d.get(next((p for p in sorted(d, key=len, reverse=True) if key == p or key.startswith(p + "_")), ""), 0)

    def draw(self, f):
        L, k = self.spec["layers"], self.k
        canvas = Image.new("RGBA", (self.x1 - self.x0, self.y1 - self.y0), (0, 0, 0, 255 if self.behind is None else 0))

        def put(key, dx=0., dy=0., opa=1.0, clip=None, worn=None):
            if worn is not None:                 # a wardrobe item: (x, y, RGBA), moved as its kind
                wx, wy, img = worn
                place = (wx, wy)
            else:
                img = self.get(key)
                if img is None:
                    return
                place = L[key][:2]
            d = self.depth(key) * self.turn_px
            dx += f["turn"][0] * d
            dy += f["turn"][1] * d * TURN_Y_SHARE
            x, y = place[0] - self.x0 + dx, place[1] - self.y0 + dy
            # a part's place to a fraction of a pixel: moved on its own grid, then laid on the canvas
            ix, iy = math.floor(x), math.floor(y)
            img = img.transform(img.size, Image.AFFINE, (1, 0, ix - x, 0, 1, iy - y), Image.BILINEAR) \
                if (x - ix or y - iy) else img
            if opa < 1 or clip is not None:
                a = np.asarray(img).copy()
                a[..., 3] = (a[..., 3] * opa).astype(np.uint8)
                if clip is not None:
                    ckey, cx, cy = clip                  # the clip's own place on the canvas
                    cimg = np.asarray(self.get(ckey))[..., 3]
                    m = np.zeros(a.shape[:2], np.uint8)
                    ox, oy = cx - ix, cy - iy
                    sx0, sy0 = max(ox, 0), max(oy, 0)
                    sx1, sy1 = min(ox + cimg.shape[1], m.shape[1]), min(oy + cimg.shape[0], m.shape[0])
                    if sx1 > sx0 and sy1 > sy0:
                        m[sy0:sy1, sx0:sx1] = cimg[sy0 - oy:sy1 - oy, sx0 - ox:sx1 - ox]
                    a[..., 3] = (a[..., 3].astype(np.uint32) * m // 255).astype(np.uint8)
                img = Image.fromarray(a)
            canvas.alpha_composite(img, (ix, iy))
            return ix, iy

        skins = [(k, o) for k, o in ((f.get("under"), f.get("under_opa", 0)), (f["face"], f["face_opa"]))
                 if k is not None and k != "calm" and o > 0]
        new, old, kind = f.get("wear_new", 255) / 255, f.get("wear_old", 0) / 255, f.get("wear_kind")
        outfit, before = f.get("outfit") or self.own, f.get("outfit_from")
        # Her wardrobe: her outfit as one still picture where her rest is (as the bake puts her body), in place of its parts
        dressed = self.own is not None and (outfit != self.own or before not in (None, self.own))
        for part in self.spec["order"]:
            if dressed and part in self.BODY:
                if part == "rest":
                    if kind == "outfit" and before is not None and old > 0:
                        put("rest", opa=old, worn=self.worn(before))
                    put("rest", opa=new if kind == "outfit" else 1.0, worn=self.worn(outfit))
            elif part == "headwear":
                put("headwear")
                acc, was = f.get("accessory"), f.get("accessory_from")
                if kind == "accessory" and was is not None and old > 0:
                    put("headwear", opa=old, worn=self.worn(was))
                if acc is not None:
                    put("headwear", opa=new if kind == "accessory" else 1.0, worn=self.worn(acc))
            elif part == "face":
                put("face")
            elif part == "nose":
                put("nose")
                for skin, opa in skins:             # her blush, its nose drawn in, over her calm skin and nose
                    put(f"face_{skin}", opa=opa)
            elif part == "eyewhite":
                self.whites = [put(f"eyewhite_{f['eye' + s]}_{s}") for s in SIDES]
            elif part == "iris":
                for i, s in enumerate(SIDES):
                    seed, wkey = f["eye" + s], f"eyewhite_{f['eye' + s]}_{s}"
                    if wkey not in L or f"iris_{seed}_{s}" not in L or self.whites[i] is None:
                        continue
                    ww, wh = L[wkey][2], L[wkey][3]
                    inward = 1 if i == 0 else -1
                    dx = (f["gaze"][0] + f["dip"] * self.dip_in * inward) * ww + f["iris"][i][0] / k
                    dy = f["gaze"][1] * wh + f["dip"] * self.dip_down * ww + f["iris"][i][1] / k
                    put(f"iris_{seed}_{s}", dx, dy, clip=(wkey, *self.whites[i]))
            elif part == "eyelash":
                for s in SIDES:
                    put(f"eyelash_{f['eye' + s]}_{s}")
            elif part == "brow":
                for i, s in enumerate(SIDES):
                    put(f"brow_{f['brows']}_{s}", f["brow"][i][0] / k, f["brow"][i][1] / k)
            elif part == "mouth":
                look, was, key = f.get("look"), f.get("look_from"), f"mouth_{f['mouth']}"
                for item, opa in ([(was, old)] if kind == "makeup" else []) + \
                        [(look, new if kind == "makeup" else 1.0)]:
                    if opa > 0:
                        put(key, opa=opa, worn=self.look_layer(item, key))
            else:
                put(part)
        # onto the panel: panel px = layer px * k + t
        W, H = self.size
        box = ((0 - self.t[0]) / k - self.x0, (0 - self.t[1]) / k - self.y0,
               (W - self.t[0]) / k - self.x0, (H - self.t[1]) / k - self.y0)
        if self.behind is None:
            drawn = canvas.convert("RGB").resize((W, H), Image.LANCZOS, box=box)
            return Image.fromarray(expand(to565(np.asarray(drawn))))
        drawn = Image.fromarray(expand(self.behind)).convert("RGBA")
        drawn.alpha_composite(canvas.resize((W, H), Image.LANCZOS, box=box))    # by its alpha: PIL premultiplies
        return Image.fromarray(expand(to565(np.asarray(drawn.convert("RGB")))))


def difference(a, b):
    """Per pixel, the largest of the three channels' differences."""
    return np.abs(np.asarray(a).astype(int) - np.asarray(b).astype(int)).max(-1)
