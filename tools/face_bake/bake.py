"""Cut each character's face parts out of the edits that make_parts.py made, for the mockup.

Each part is a rectangle of the face (an eye with its brow, or the mouth) in one state (closed, wide, laughing...),
showing the edit only where it changed her, with a soft edge, and her base picture elsewhere (part_mask). The open eyes and the closed smile are cut from the
base picture itself, so every state of a region is a sprite and changing state is a cross-fade between two of them.

Every character is scaled and moved so that her eyes land where Xiaoman's are, so one set of layouts (where the face
sits on the screen, where the speech bubble goes) serves them all.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\bake.py [name ...]
With no names it bakes every character in characters/. Writes tools/face_mockup/parts/<name>/: base.webp, one PNG per
sprite and parts.json (where each sprite goes); and tools/face_mockup/parts/characters.json, the list of characters.
"""

import json
import pathlib
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = pathlib.Path(__file__).parent
CHARACTERS = HERE / "characters"
OUT = HERE.parent / "face_mockup" / "parts"
REFERENCE = "xiaoman"          # whose eyes set the place and size of every face
SCALE = 0.75                   # the mockup's working resolution, relative to the reference's base picture
CANVAS = (864, 1152)           # the baked base picture's size
FEATHER = 22                   # the soft edge of each sprite, in the reference's base pixels
# Where she looks moves only her irises: her own irises, cut from the base picture, moved inside each eye's opening over
# the whites of the `eyes_blank` edit (her eyes with no irises). Her lids and lashes stay the base's, and both eyes move
# the same way. Asked to move the irises, Qwen redrew the lids a little differently each time, and each eye by its own
# amount. The move, as a share of the openings' mean width and height (`openings` in face.json):
# The steps on the way ("left1", "left2", then "left") let the board move her eyes in cuts, not cross-fades, which would
# show two irises at once.
GAZE_FULL = {"left": (-.22, 0), "right": (.22, 0), "up": (0, -.16), "down": (0, .08)}
GAZE_STEPS = 3
GAZE = {f"{d}{i if i < GAZE_STEPS else ''}": (fx * i / GAZE_STEPS, fy * i / GAZE_STEPS)
        for d, (fx, fy) in GAZE_FULL.items() for i in range(1, GAZE_STEPS + 1)}

# The states of each region, and the edit each comes from. The base picture gives "open" and "smile".
STATES = {
    "eyeL": ["closed", "half", "happy", "wide", "sad", "annoyed", *GAZE],
    "eyeR": ["closed", "half", "happy", "wide", "sad", "annoyed", *GAZE],
    "mouth": ["a", "talk", "o", "laugh", "frown", "pout"],
}


def feather_mask(w, h, f):
    x = np.minimum(np.arange(w), np.arange(w)[::-1]) / f
    y = np.minimum(np.arange(h), np.arange(h)[::-1]) / f
    m = np.clip(np.minimum.outer(y, x), 0, 1)
    return (m * m * (3 - 2 * m) * 255).astype(np.uint8)


def dilate(m, n=3):
    return np.asarray(Image.fromarray(m.astype(np.uint8) * 255).filter(ImageFilter.MaxFilter(n))) > 0


def opening(m, n):
    """The mask without its features narrower than n px"""
    eroded = np.asarray(Image.fromarray(m.astype(np.uint8) * 255).filter(ImageFilter.MinFilter(n))) > 0
    return dilate(eroded, n)


def hull(m):
    """The convex hull of a mask, filled"""
    ys, xs = np.nonzero(m)
    pts = sorted(set(zip(xs.tolist(), ys.tolist())))
    if len(pts) < 3:
        return m

    def half(points):
        out = []
        for p in points:
            while len(out) >= 2 and (out[-1][0] - out[-2][0]) * (p[1] - out[-2][1]) - \
                    (out[-1][1] - out[-2][1]) * (p[0] - out[-2][0]) <= 0:
                out.pop()
            out.append(p)
        return out[:-1]
    poly = half(pts) + half(pts[::-1])
    img = Image.new("L", (m.shape[1], m.shape[0]), 0)
    ImageDraw.Draw(img).polygon(poly, fill=255)
    return np.asarray(img) > 0


def grow_within(seed, allowed):
    """The parts of `allowed` connected to `seed`"""
    while True:
        grown = dilate(seed) & allowed
        if (grown == seed).all():
            return seed
        seed = grown


def eye_masks(base, blank, box, margin=14):
    """Around one eye's opening: the eyeball (the whites of the blank edit, with the iris) and the iris (where the base
    differs from the blank whites), as soft masks over the crop they were found in."""
    x0, y0, x1, y1 = box
    crop = (x0 - margin, y0 - margin, x1 + margin, y1 + margin)
    b = np.asarray(base.crop(crop)).astype(int)
    w = np.asarray(blank.crop(crop)).astype(int)
    # The whites are light and less red than her skin (about 250,233,221 against 253,210,185)
    light = (w.mean(axis=2) > 160) & (w[..., 0] - w[..., 1] < 26)
    differs = np.abs(b - w).max(axis=2) > 25

    # The eyeball: the light pixels connected to the iris, so skin of the same colour outside the lids is left out;
    # strokes narrower than 5 px (lashes) are cut off it
    ball = grow_within(differs & light, light)
    ball = opening(ball, 5) & ball
    # The iris: a circle cut by the lids, so convex. Its solid core (where her picture differs from the blank whites,
    # without strokes narrower than 7 px), its hull, inside the eyeball; then the eyeball's part joined to it
    core = opening(differs & ball, 7)
    iris = hull(core) & ball
    ball = grow_within(iris, ball)
    soft = lambda m: Image.fromarray(m.astype(np.uint8) * 255).filter(ImageFilter.GaussianBlur(.7))
    return crop, soft(ball | iris), soft(iris)


REDRAWN = 40        # a channel this far from the base: the edit redrew the pixel (a lid, a lash, the mouth)


# The parts that show only what their edit changed (part_mask). The mouth sits on plain skin, where an edit changes
# the mouth and, to open it wide, Qwen moves her jaw too. The eyes are the whole box: their edits redraw lids, lashes
# and brows among her hair, where Qwen also nudges every strand, and the changes join up across the box.
SHAPED = {"mouth"}
CHANGED = 24        # a channel this far from the base, after the tone match: the edit changed her there
CHANGE_MARGIN = 8   # base pixels of the edit kept around what it changed, then a soft edge as wide


def part_mask(base, whole, region, box, feather):
    """Where a part shows the edit, as a soft mask the size of its box. A region not in SHAPED: the whole box, with
    its soft edge. A region in SHAPED: where the edit changed her (its strokes closed
    up into shapes), the shapes that reach the box's inside and stay within the box, with a margin and a soft edge,
    and the box's own soft edge over it. Everywhere else the part is her base picture, so a seam can only fall where
    the two agree. A change that runs out of the box cannot be shown whole, so it is left out: to open her mouth wide
    Qwen moved her jaw, and a soft rectangle showed two jaw lines where its edge crossed them. check_parts.py says
    when a part's own drawing reaches its soft edge, and the box it needs."""
    x0, y0, x1, y1 = box
    if region not in SHAPED:
        return Image.fromarray(feather_mask(x1 - x0, y1 - y0, feather))
    d = np.abs(np.asarray(whole.crop(box)).astype(int) - np.asarray(base.crop(box)).astype(int)).max(axis=2)
    img = Image.fromarray((d > CHANGED).astype(np.uint8) * 255)
    solid = np.asarray(img.filter(ImageFilter.MaxFilter(7)).filter(ImageFilter.MinFilter(7))) > 0
    f = int(feather)
    inner = np.zeros_like(solid)
    inner[f:y1 - y0 - f, f:x1 - x0 - f] = True
    rim = ~np.pad(np.ones((y1 - y0 - 4, x1 - x0 - 4), bool), 2)
    shape = grow_within(solid & inner, solid) & ~grow_within(solid & rim, solid)
    n = 2 * CHANGE_MARGIN + 1
    grown = Image.fromarray(shape.astype(np.uint8) * 255).filter(ImageFilter.MaxFilter(n))
    soft = np.asarray(grown.filter(ImageFilter.GaussianBlur(CHANGE_MARGIN / 2)), float)
    return Image.fromarray((soft * feather_mask(x1 - x0, y1 - y0, feather) / 255).astype(np.uint8))


def edit_on_base(face, base, file, box):
    """An edit, its colours matched to the base picture around one part (`box`), pasted into her whole picture.

    Qwen gives an edit back slightly darker and warmer than her picture, more in bright skin than in dark hair (2 to 10
    of 255), which shows as a patch where the part sits. Per channel, a straight line (gain and offset) maps the edit's
    values to the base's, fitted on the pixels the edit did not redraw inside the part's box: the shift is not the same
    across an edit (on DeepSeek-chan's, none at the top of the band, 7 at the mouth). A line, not a curve learned value
    by value: such a curve wanders on colours the part's untouched pixels rarely have, and turned her tongue salmon.
    check_parts.py measures what is left."""
    edit = Image.open(file).convert("RGB")
    x, y = face["face_box"][:2]
    e = np.asarray(edit).astype(float)
    b = np.asarray(base.crop((x, y, x + edit.width, y + edit.height))).astype(float)
    inside = np.zeros(e.shape[:2], bool)
    inside[max(0, box[1] - y):max(0, box[3] - y), max(0, box[0] - x):max(0, box[2] - x)] = True
    kept = (np.abs(e - b).max(axis=2) < REDRAWN) & inside
    out = np.empty_like(e)
    for c in range(3):
        ec, bc = e[..., c][kept], b[..., c][kept]
        gain, offset = np.polyfit(ec, bc, 1)
        out[..., c] = np.clip(e[..., c] * gain + offset, 0, 255)
    whole = base.copy()
    whole.paste(Image.fromarray(np.rint(out).astype(np.uint8)), (x, y))
    return whole


def picture(folder, face, base, region, state):
    """Her whole picture in one state of a region, or None if the edit it comes from is missing."""
    part = "eyes" if region.startswith("eye") else "mouth"
    if state in GAZE:
        blank_file = folder / "eyes_blank.png"
        if not blank_file.exists():
            return None
        blank = edit_on_base(face, base, blank_file, face["regions"][region])
        ops = face["openings"].values()
        fx, fy = GAZE[state]
        dx = round(fx * np.mean([o[2] - o[0] for o in ops]))
        dy = round(fy * np.mean([o[3] - o[1] for o in ops]))
        whole = base.copy()
        for eye in ("eyeL", "eyeR"):
            crop, ball, iris = eye_masks(base, blank, face["openings"][eye])
            b, w = base.crop(crop), blank.crop(crop)
            layer = Image.composite(w, b, ball)                            # the whites where the iris was
            moved, moved_mask = Image.new("RGB", b.size), Image.new("L", b.size, 0)
            moved.paste(b, (dx, dy))
            moved_mask.paste(iris, (dx, dy))
            inside = Image.fromarray((np.asarray(moved_mask, float) * np.asarray(ball, float) / 255).astype(np.uint8))
            whole.paste(Image.composite(moved, layer, inside), crop[:2])  # the iris moved, kept inside the eyeball
        return whole
    src = folder / f"{part}_{state}.png"
    if not src.exists():
        return None
    return edit_on_base(face, base, src, face["regions"][region])


def eyes(face):
    (a0, a1, a2, a3), (b0, b1, b2, b3) = face["regions"]["eyeL"], face["regions"]["eyeR"]
    left, right = np.array([(a0 + a2) / 2, (a1 + a3) / 2]), np.array([(b0 + b2) / 2, (b1 + b3) / 2])
    return (left + right) / 2, np.linalg.norm(right - left)


def bake(name, reference):
    folder = CHARACTERS / name
    face = json.loads((folder / "face.json").read_text(encoding="utf-8"))
    base = Image.open(folder / "base.png").convert("RGB")
    ref_mid, ref_dist = eyes(reference)
    mid, dist = eyes(face)
    f = SCALE * ref_dist / dist                           # base pixels to baked pixels
    off = ref_mid * SCALE - mid * f                       # baked = base * f + off
    out = OUT / name
    out.mkdir(parents=True, exist_ok=True)

    canvas = Image.new("RGB", CANVAS, "black")
    canvas.paste(base.resize((round(base.width * f), round(base.height * f)), Image.LANCZOS),
                 (round(off[0]), round(off[1])))
    canvas.save(out / "base.webp", quality=92)
    manifest = {"name": face["name"], "name_zh": face["name_zh"], "width": CANVAS[0], "height": CANVAS[1], "regions": {}}

    for region, box in face["regions"].items():
        x0, y0, x1, y1 = box
        size = (round((x1 - x0) * f), round((y1 - y0) * f))
        feather = FEATHER * dist / ref_dist

        def sprite(picture, state):
            rgba = picture.crop(box).convert("RGBA")
            rgba.putalpha(part_mask(base, picture, region, box, feather))
            rgba.resize(size, Image.LANCZOS).save(out / f"{region}_{state}.png")
            return f"{region}_{state}.png"

        first = "open" if region.startswith("eye") else "smile"
        states = {first: sprite(base, first)}
        for state in STATES[region]:
            whole = picture(folder, face, base, region, state)
            if whole is None:
                print(f"{name}: no edit for {region} '{state}'")
                continue
            states[state] = sprite(whole, state)
        manifest["regions"][region] = {"x": round(x0 * f + off[0]), "y": round(y0 * f + off[1]),
                                       "w": size[0], "h": size[1], "states": states}
    (out / "parts.json").write_text(json.dumps(manifest, indent=1, ensure_ascii=False), encoding="utf-8")
    print(f"{name}: baked {sum(len(r['states']) for r in manifest['regions'].values())} sprites into {out}")


def main():
    reference = json.loads((CHARACTERS / REFERENCE / "face.json").read_text(encoding="utf-8"))
    names = sys.argv[1:] or sorted(p.name for p in CHARACTERS.iterdir() if (p / "face.json").exists())
    for name in names:
        bake(name, reference)
    baked = sorted(p.name for p in OUT.iterdir() if (p / "parts.json").exists())
    order = [REFERENCE] + [n for n in baked if n != REFERENCE]
    (OUT / "characters.json").write_text(json.dumps(
        [{"id": n, **{k: json.loads((OUT / n / "parts.json").read_text(encoding="utf-8"))[k] for k in ("name", "name_zh")}} for n in order],
        indent=1, ensure_ascii=False), encoding="utf-8")


if __name__ == "__main__":
    main()
