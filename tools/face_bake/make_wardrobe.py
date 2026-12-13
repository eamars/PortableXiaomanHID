"""Make a character's wardrobe (ADR-013): her calm picture edited by the local Qwen image editor into each outfit,
accessory and look of makeup she can wear, lined up with her calm picture as her seeds are.

`make_wardrobe.py <name> [item ...]` makes TRIES candidates of each item named (every item with none), each moved back
onto her calm picture (image_service.align), into logs/wardrobe/<name>/<item>_<n>.png with a sheet of them,
<item>.png, for the owner to pick from. `take <item> N` keeps candidate N as characters/<name>/wardrobe/<item>.png,
which make_layers.py --wardrobe splits. wardrobe.json lists her wardrobe: each item's kind, the seed it was made with,
and `words`, what it is in a few words, as her agent is told it; her own outfit is in it too, `own`, with no picture. The prompts are in ITEMS; how far each candidate changed her calm picture is
printed, and the sheet shows where it changed.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_wardrobe.py <name> [item ... | take ITEM N]
Needs the image service (text_to_image_comfyui) running at http://127.0.0.1:8191.
"""

import json
import pathlib
import shutil
import sys

import numpy as np
from PIL import Image, ImageDraw

from image_service import CHARACTERS, align, upload
from make_seeds import edit

ROOT = pathlib.Path(__file__).resolve().parents[2]
SEED = 20261301
TRIES = 3

KEEP_FACE = ("Keep her face and expression, her head's position, angle and size, her hair, her neck, her pose and the "
             "outline of her shoulders, the art style, line work and colours, and the plain white background exactly "
             "the same.")

# item: (kind, what to ask for). An outfit changes only her clothes; an accessory adds one thing; makeup changes only
# her face's colours
ITEMS = {
    "sailor": ("outfit", "Change only her clothes: dress her in a navy and white Japanese sailor school uniform with a "
                         "wide sailor collar and a red neckerchief. " + KEEP_FACE),
    "sweater": ("outfit", "Change only her clothes: dress her in a soft, loose cream-coloured knit sweater with a round "
                          "neckline that shows her collarbones. " + KEEP_FACE),
    "hoodie": ("outfit", "Change only her clothes: dress her in a casual pale blue hoodie, its hood down behind her "
                         "neck and its drawstrings hanging in front. " + KEEP_FACE),
    # the other girls' clothes, in words (the editor takes one picture): Claude-chan's and DeepSeek-chan's
    "claude_blouse": ("outfit", "Change only her clothes: dress her in an elegant cream-white blouse with a high "
                                "ruffled stand collar, a cascade of soft ruffles down the front, a thin gold chain "
                                "necklace, and a large orange daisy brooch with a gold centre at her throat, under a "
                                "cream open jacket. " + KEEP_FACE),
    "maid": ("outfit", "Change only her clothes: dress her in a classic maid dress, dark navy with puffed sleeves, a "
                       "white blouse with a small collar, a white frilled apron with ruffled straps over her shoulders, "
                       "and a large dark navy bow with a blue gem at her collar. " + KEEP_FACE),
    "maid_headband": ("accessory", "Add only a white frilled lace maid headband on her head, sitting on top of her "
                                   "hair behind her bangs. Change nothing else: " + KEEP_FACE.replace("her hair, ", "the rest of her hair, ")),
    "daisy_pin": ("accessory", "Add only a large orange daisy flower hairpin with a gold centre on the right side of "
                               "her head (the right of the picture), with a black ribbon bow and a gold tassel hanging "
                               "below it. Change nothing else: " + KEEP_FACE.replace("her hair, ", "the rest of her hair, ")),
    "hairclip": ("accessory", "Add only a small white flower hair clip pinned in her bangs on the right side of the "
                              "picture, above her eye. Change nothing else: " + KEEP_FACE.replace("her hair, ", "the rest of her hair, ")),
    "makeup": ("makeup", "Give her light makeup: soft pink eyeshadow on her upper eyelids and coral pink lipstick on "
                         "her lips. Change nothing else: keep her face's shape and expression, her eyes, her head's "
                         "position, angle and size, her hair, her clothes, her pose, the art style and line work, and "
                         "the plain white background exactly the same."),
}


def sheet(calm, imgs, crop, path):
    """The candidates side by side, under each the parts of her picture it changed (red)"""
    x0, y0, x1, y1 = crop
    w = 360
    h = int(w * (y1 - y0) / (x1 - x0))
    out = Image.new("RGB", (w * len(imgs), 2 * h + 24), "white")
    d = ImageDraw.Draw(out)
    c = np.asarray(calm).astype(np.int16)
    for i, img in enumerate(imgs):
        out.paste(img.crop(crop).resize((w, h), Image.LANCZOS), (i * w, 24))
        changed = np.abs(np.asarray(img).astype(np.int16) - c).max(2) > 24
        diff = np.asarray(calm).copy() // 2 + 127
        diff[changed] = (220, 40, 40)
        out.paste(Image.fromarray(diff.astype(np.uint8)).crop(crop).resize((w, h), Image.LANCZOS), (i * w, 24 + h))
        d.text((i * w + 6, 6), str(i + 1), fill="black")
    out.save(path)


def main():
    name, wanted = sys.argv[1], sys.argv[2:]
    seeds = CHARACTERS / name / "seeds"
    logs = ROOT / "logs" / "wardrobe" / name
    if wanted[:1] == ["take"]:
        item, n = wanted[1], int(wanted[2])
        folder = CHARACTERS / name / "wardrobe"
        folder.mkdir(exist_ok=True)
        shutil.copy(logs / f"{item}_{n}.png", folder / f"{item}.png")
        spec_path = folder / "wardrobe.json"
        spec = json.loads(spec_path.read_text(encoding="utf-8")) if spec_path.exists() else {}
        spec.setdefault(item, {}).update({"kind": ITEMS[item][0], "seed": SEED + n - 1})
        spec_path.write_text(json.dumps(spec, indent=1) + "\n", encoding="utf-8")
        print(f"{item}: candidate {n} kept as {folder / (item + '.png')}")
        return
    logs.mkdir(parents=True, exist_ok=True)
    calm = Image.open(seeds / "calm.png").convert("RGB")
    source = upload(seeds / "calm.png")
    W, H = calm.size
    crop = (0, 0, W, H)
    for item in wanted or list(ITEMS):
        imgs = []
        for t in range(TRIES):
            img, dx, dy, changed = align(calm, edit(source, ITEMS[item][1], SEED + t, keep=""))
            img.save(logs / f"{item}_{t + 1}.png")
            imgs.append(img)
            print(f"{item} {t + 1}: moved {dx},{dy} px, changed {changed:.1%}", flush=True)
        sheet(calm, imgs, crop, logs / f"{item}.png")


if __name__ == "__main__":
    main()
