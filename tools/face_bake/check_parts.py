"""Check each character's parts against her base picture: their colour, and how they sit on her.

Tone: of the pixels a part shows (its mask, part_mask in bake.py), those the edit did not redraw (no channel more than
REDRAWN from the base) are her untouched skin and hair; their median difference from the base, per channel, is what is
left of the edit's tone shift after bake.py matched it. A part with a shift shows as a patch of slightly different
colour, however soft its edge; 3 of 255 or more is marked.

Sheet: every state of every region drawn as the board blends it onto her base picture, with its box in green, into
logs/parts_<name>.png. Look at it for what numbers cannot say well: a drawing that fades out at the box's soft edge (the
laughing mouth did, before its box was grown), two lines where an edit moved one (her jaw), a part that lost its
drawing. A box is changed in characters/<name>/face.json.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\check_parts.py [name ...]
"""

import json
import sys

import numpy as np
from PIL import Image, ImageDraw

from bake import CHARACTERS, FEATHER, REDRAWN, REFERENCE, STATES, GAZE, eyes, part_mask, picture

LOGS = CHARACTERS.parents[2] / "logs"
MARGIN = 45         # base pixels around a box in the sheet


def main():
    _, ref_dist = eyes(json.loads((CHARACTERS / REFERENCE / "face.json").read_text(encoding="utf-8")))
    names = sys.argv[1:] or sorted(p.name for p in CHARACTERS.iterdir() if (p / "face.json").exists())
    LOGS.mkdir(exist_ok=True)
    for name in names:
        folder = CHARACTERS / name
        face = json.loads((folder / "face.json").read_text(encoding="utf-8"))
        base = Image.open(folder / "base.png").convert("RGB")
        feather = FEATHER * eyes(face)[1] / ref_dist
        b_all = np.asarray(base).astype(float)
        print(f"{name}: tone left where the part shows (R, G, B, of 255)")
        rows = []
        for region, box in face["regions"].items():
            x0, y0, x1, y1 = box
            row = []
            for state in STATES[region]:
                if state in GAZE and state not in ("left", "right", "up", "down"):
                    continue                                    # the steps on the way look like the full gaze
                whole = picture(folder, face, base, region, state)
                if whole is None:
                    continue
                mask = np.asarray(part_mask(base, whole, region, box, feather)) / 255
                d = np.asarray(whole.crop(box)).astype(int) - b_all[y0:y1, x0:x1].astype(int)
                shown = (mask > .5) & (np.abs(d).max(axis=2) < REDRAWN)
                r, g, b = np.median(d[shown], axis=0) if shown.any() else (0, 0, 0)
                mark = "  <-- tone" if max(abs(r), abs(g), abs(b)) >= 3 else ""
                print(f"  {region:5s} {state:8s} {r:+4.0f} {g:+4.0f} {b:+4.0f}{mark}")

                a = np.zeros(b_all.shape[:2] + (1,))
                a[y0:y1, x0:x1, 0] = mask
                tile = Image.fromarray((b_all * (1 - a) + np.asarray(whole) * a).astype(np.uint8))
                tile = tile.crop((x0 - MARGIN, y0 - MARGIN, x1 + MARGIN, y1 + MARGIN))
                draw = ImageDraw.Draw(tile)
                draw.rectangle((MARGIN, MARGIN, MARGIN + x1 - x0, MARGIN + y1 - y0), outline=(0, 255, 0))
                draw.text((3, 2), f"{region} {state}", fill=(255, 255, 0))
                row.append(tile)
            rows.append(row)
        h = 220
        rows = [[t.resize((round(t.width * h / t.height), h)) for t in row] for row in rows]
        sheet = Image.new("RGB", (max(sum(t.width + 4 for t in row) for row in rows), len(rows) * (h + 4)), "white")
        for i, row in enumerate(rows):
            x = 0
            for t in row:
                sheet.paste(t, (x, i * (h + 4)))
                x += t.width + 4
        out = LOGS / f"parts_{name}.png"
        sheet.save(out)
        print(f"  the sheet: {out}")


if __name__ == "__main__":
    main()
