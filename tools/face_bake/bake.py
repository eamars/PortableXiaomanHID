"""Cut each character's face parts out of the edits that make_parts.py made, for the mockup.

Each part is a rectangle of the face (an eye with its brow, or the mouth) in one state (closed, wide, laughing...),
with a soft edge so it sits on the base picture without a seam. The open eyes and the closed smile are cut from the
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
# Where she looks only moves her irises: for these states only the eye's opening (`openings` in face.json) is taken from
# the edit, the rest of the sprite from the base. Asked to move the irises, Qwen often redraws the hair over the eyes too.
GAZE = {"left", "right", "up", "down"}

# The states of each region, and the edit each comes from. The base picture gives "open" and "smile".
STATES = {
    "eyeL": ["closed", "half", "happy", "wide", "left", "right", "up", "down", "sad", "annoyed"],
    "eyeR": ["closed", "half", "happy", "wide", "left", "right", "up", "down", "sad", "annoyed"],
    "mouth": ["a", "talk", "o", "laugh", "frown", "pout"],
}


def feather_mask(w, h, f):
    x = np.minimum(np.arange(w), np.arange(w)[::-1]) / f
    y = np.minimum(np.arange(h), np.arange(h)[::-1]) / f
    m = np.clip(np.minimum.outer(y, x), 0, 1)
    return (m * m * (3 - 2 * m) * 255).astype(np.uint8)


def opening_mask(size, box, k):
    """A soft ellipse a little larger than the eye's opening; k is the character's size against the reference's."""
    x0, y0, x1, y1 = box
    grow, soft = float(4 * k), float(4 * k)
    mask = Image.new("L", size, 0)
    ImageDraw.Draw(mask).ellipse((x0 - grow, y0 - grow, x1 + grow, y1 + grow), fill=255)
    return mask.filter(ImageFilter.GaussianBlur(soft))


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
        mask = Image.fromarray(feather_mask(x1 - x0, y1 - y0, FEATHER * dist / ref_dist))

        def sprite(picture, state):
            rgba = picture.crop(box).convert("RGBA")
            rgba.putalpha(mask)
            rgba.resize(size, Image.LANCZOS).save(out / f"{region}_{state}.png")
            return f"{region}_{state}.png"

        first = "open" if region.startswith("eye") else "smile"
        states = {first: sprite(base, first)}
        for state in STATES[region]:
            src = folder / f"{'eyes' if region.startswith('eye') else 'mouth'}_{state}.png"
            if not src.exists():
                print(f"{name}: no {src.name}, so {region} has no '{state}'")
                continue
            whole = base.copy()
            edit = base.copy()
            edit.paste(Image.open(src).convert("RGB"), tuple(face["face_box"][:2]))
            if state in GAZE:
                whole.paste(edit, (0, 0), opening_mask(base.size, face["openings"][region], dist / ref_dist))
            else:
                whole = edit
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
