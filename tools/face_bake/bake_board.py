"""Bake one character's face for the board: her picture and every part, at the panel's pixels, in LVGL's formats.

For each layout of the screen (the face alone, or the face beside the speech bubble) it writes the base picture the
size of the screen (RGB565), and each part's states (RGB565 with an 8-bit alpha). A part is cut to the rectangle where
it differs from the base picture, so a state that only moves the irises is small, and the eyes open and the mouth's
smile, which are the base picture itself, are empty. Everything goes into one file, written to the board's `face`
partition (idf.py flash does it when the file is there; the remote control's /face upload does it over Wi-Fi).

The layouts are the mockup's (tools/face_mockup/index.html, LAYOUT): where the face's centre is on the baked canvas
and how large it is drawn on the panel.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\bake_board.py [name] [--preview]
Writes tools/face_bake/board/<name>.bin; --preview also writes a PNG of each layout with every part's rectangle.

The file, little-endian: "XFAC", version 1, the panel's width and height (u16 each), the number of images (u32); then
per image a 32-byte name ("<layout>/<region>/<state>"), x, y, w, h (u16 each, on the panel), format (u32: 0 RGB565,
1 RGB565 then the A8 plane) and where its pixels start and how many bytes they are (u32 each). Pixels start on 4 bytes.
"""

import json
import pathlib
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

from bake import CHARACTERS, FEATHER, GAZE, REFERENCE, SCALE, STATES, eyes, feather_mask, opening_mask

HERE = pathlib.Path(__file__).parent
OUT = HERE / "board"
PANEL = (456, 280)                                       # landscape, as LVGL sees it after rotation
LAYOUTS = {"face": {"cx": 450, "cy": 446, "s": .94},     # the mockup's landscape layouts
           "talk": {"cx": 352, "cy": 452, "s": .62}}
DIFF = 6            # a part's pixel counts as changed when it differs from the base by more than this (of 255)
FORMAT_RGB565, FORMAT_RGB565A8 = 0, 1


def rgb565(rgb):
    a = rgb.astype(np.uint16)
    return ((a[..., 0] >> 3) << 11) | ((a[..., 1] >> 2) << 5) | (a[..., 2] >> 3)


def place(img, k, t, mode):
    """The master picture scaled by k and moved by t, on a panel-sized picture."""
    scaled = img.resize((round(img.width * k), round(img.height * k)), Image.LANCZOS)
    panel = Image.new(mode, PANEL, 0)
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
        mask = Image.new("L", base.size, 0)
        mask.paste(Image.fromarray(feather_mask(x1 - x0, y1 - y0, FEATHER * dist / ref_dist)), (x0, y0))
        for state in STATES[region]:
            src = folder / f"{'eyes' if region.startswith('eye') else 'mouth'}_{state}.png"
            if not src.exists():
                print(f"{name}: no {src.name}, so {region} has no '{state}'")
                continue
            edit = base.copy()
            edit.paste(Image.open(src).convert("RGB"), tuple(face["face_box"][:2]))
            if state in GAZE:
                whole = base.copy()
                whole.paste(edit, (0, 0), opening_mask(base.size, face["openings"][region], dist / ref_dist))
            else:
                whole = edit
            pictures[(region, state)] = (whole, mask)

    OUT.mkdir(parents=True, exist_ok=True)
    images = []                                          # (name, x, y, w, h, format, bytes)
    for layout, L in LAYOUTS.items():
        k = f * L["s"]                                   # panel = master * k + t
        t = (off - np.array([L["cx"], L["cy"]])) * L["s"] + np.array(PANEL) / 2
        panel_base = np.asarray(place(base, k, t, "RGB"))
        images.append((f"{layout}/base", 0, 0, PANEL[0], PANEL[1], FORMAT_RGB565,
                       rgb565(panel_base).astype("<u2").tobytes()))
        sheet = Image.fromarray(panel_base).convert("RGB") if preview else None

        for (region, state), (whole, mask) in pictures.items():
            rgb = np.asarray(place(whole, k, t, "RGB")).astype(np.int16)
            alpha = np.asarray(place(mask, k, t, "L"))
            change = np.abs(rgb - panel_base.astype(np.int16)).max(axis=2) * (alpha / 255.0)
            ys, xs = np.nonzero(change > DIFF)
            if len(xs) == 0:
                continue
            # The changed rectangle, a pixel wider, on even pixels (the flush redraws even-aligned areas anyway)
            x0, y0 = max(0, (xs.min() - 1) & ~1), max(0, (ys.min() - 1) & ~1)
            x1, y1 = min(PANEL[0], (xs.max() + 3) & ~1), min(PANEL[1], (ys.max() + 3) & ~1)
            part = rgb[y0:y1, x0:x1].astype(np.uint8)
            a = alpha[y0:y1, x0:x1]
            images.append((f"{layout}/{region}/{state}", x0, y0, x1 - x0, y1 - y0, FORMAT_RGB565A8,
                           rgb565(part).astype("<u2").tobytes() + a.astype(np.uint8).tobytes()))
            if sheet is not None:
                ImageDraw.Draw(sheet).rectangle((x0, y0, x1 - 1, y1 - 1), outline=(255, 0, 0))
        if sheet is not None:
            sheet.save(OUT / f"{name}_{layout}.png")

    head = struct.pack("<4sIHHI", b"XFAC", 1, PANEL[0], PANEL[1], len(images))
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


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    bake(args[0] if args else REFERENCE, "--preview" in sys.argv)
