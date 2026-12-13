"""Make a character's wardrobe (ADR-013): her calm picture edited by the local Qwen image editor into each outfit,
accessory and look of makeup she can wear, lined up with her calm picture as her seeds are.

`make_wardrobe.py <name> [item ...]` makes TRIES candidates of each item named (every item with none), each moved back
onto her calm picture (image_service.align), into logs/wardrobe/<name>/<item>_<n>.png with a sheet of them,
<item>.png, for the owner to pick from. `take <item> N` keeps candidate N as characters/<name>/wardrobe/<item>.png,
which make_layers.py --wardrobe splits. wardrobe.json lists her wardrobe: each item's kind, the seed it was made with,
and `words`, what it is in a few words, as her agent is told it; her own outfit is in it too, `own`, with no picture. The prompts are in ITEMS; how far each candidate changed her calm picture is
printed, and the sheet shows where it changed.

A look of makeup is drawn on every expression of hers: `<name> <look> --states [state ...]` makes STATE_TRIES candidates
of each state's seed made up (every state with a mouth but calm, whose picture is the look's own) into
logs/wardrobe/<name>/<look>/ with one sheet, <look>_states.png; `take <look> <state> N` (or `all`) keeps them in
characters/<name>/wardrobe/<look>/seeds/.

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
    "coral": ("makeup", "Give her light makeup: soft pink eyeshadow on her upper eyelids and coral pink lipstick on "
                         "her lips. Change nothing else: keep her face's shape and expression, her eyes, her head's "
                         "position, angle and size, her hair, her clothes, her pose, the art style and line work, and "
                         "the plain white background exactly the same."),
}


# A look of makeup is drawn on each of her expressions (ADR-013: her mouths per look): its prompt asked of each state's
# seed, keeping that mouth's shape. Calm's is the look's own picture
# Told what her mouth is, Qwen keeps it; asked only to keep "her mouth", it closes every mouth into neat painted lips
LOOK_STATE = ("Give her coral pink lipstick on her lips only. "
              "Do not change her mouth's shape at all: {mouth} Keep it exactly so, the same size and in the same place, "
              "only her lips coloured. Change nothing else: keep her expression, her eyes and eyelids, her eyebrows, "
              "her face's shape, her head's position, angle and size, her hair, her clothes, her pose, the art style "
              "and line work, and the plain white background exactly the same.")
MOUTHS = {      # each state's mouth in words, as her seed shows it
    "happy": "it is a wide closed-mouth smile, a curved line.",
    "laugh": "it is wide open in a laugh, showing her upper teeth and tongue.",
    "surprised": "it is open in a small round 'o', dark inside.",
    "sad": "it is a small closed frown.",
    "pout": "it is a tiny downturned frown, a short curved line, closed.",
    "talk_a": "it is open, saying 'ah', showing a little of her upper teeth.",
    "talk": "it is a little open, in the middle of a word.",
    "thinking": "it is softly closed with a faint smile.",
    "smile": "it is a gentle closed-mouth smile, a curved line.",
    "dizzy": "it is a small wavy open mouth, slightly open, dark inside.",
    "shy": "it is a small embarrassed smile.",
    "angry": "it is a tight frown with her clenched teeth showing, white teeth between her lips.",
    "sultry": "it is a soft smile with her lips slightly parted.",
    "flushed": "it is slightly open as if panting, dark inside.",
    "tease": "it is a mischievous smile with the tip of her tongue sticking out.",
    "disgust": "it is a small grimace with her clenched teeth showing, the corners pulled down.",
    "kiss": "her lips are puckered forward in a small rounded kiss pucker.",
}
STATE_TRIES = 2
FACE_BOX = (330, 380, 830, 880)     # her eyes and mouth, in her calm picture's pixels (her seeds are lined up with it)


def mouth_states(name):
    """Her states that have a mouth of their own: each `mouth_<state>` of her layer set"""
    spec = json.loads((CHARACTERS / name / "layers" / "layers.json").read_text(encoding="utf-8"))
    return sorted(k[len("mouth_"):] for k in spec["layers"] if k.startswith("mouth_"))


def look_states(name, look, states):
    """Each state's seed made up as the look: STATE_TRIES candidates each, lined up with the seed, into
    logs/wardrobe/<name>/<look>/<state>_<n>.png, and one sheet of all of them (<look>_states.png): each state's own
    face, then its candidates"""
    seeds = CHARACTERS / name / "seeds"
    logs = ROOT / "logs" / "wardrobe" / name / look
    logs.mkdir(parents=True, exist_ok=True)
    for state in states:
        seed = Image.open(seeds / f"{state}.png").convert("RGB")
        source = upload(seeds / f"{state}.png")
        for t in range(STATE_TRIES):
            img, dx, dy, changed = align(seed, edit(source, LOOK_STATE.format(mouth=MOUTHS[state]), SEED + t, keep=""))
            img.save(logs / f"{state}_{t + 1}.png")
            print(f"{look} {state} {t + 1}: moved {dx},{dy} px, changed {changed:.1%}", flush=True)
    states_sheet(name, look)


def states_sheet(name, look):
    seeds = CHARACTERS / name / "seeds"
    logs = ROOT / "logs" / "wardrobe" / name / look
    rows = [s for s in mouth_states(name) if (logs / f"{s}_1.png").exists()]
    cell = 220
    out = Image.new("RGB", (cell * (1 + STATE_TRIES) + 90, cell * len(rows)), "white")
    d = ImageDraw.Draw(out)
    for r, state in enumerate(rows):
        pics = [seeds / f"{state}.png"] + [logs / f"{state}_{t + 1}.png" for t in range(STATE_TRIES)]
        d.text((6, r * cell + cell // 2), state, fill="black")
        for c, p in enumerate(pics):
            if p.exists():
                out.paste(Image.open(p).convert("RGB").crop(FACE_BOX).resize((cell, cell), Image.LANCZOS),
                          (90 + c * cell, r * cell))
        for c in range(1, 1 + STATE_TRIES):
            d.text((90 + c * cell + 6, r * cell + 6), str(c), fill="black")
    out.save(ROOT / "logs" / "wardrobe" / name / f"{look}_states.png")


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
    if wanted[1:2] == ["--states"]:
        look = wanted[0]
        calm_made = CHARACTERS / name / "wardrobe" / f"{look}.png"
        if not calm_made.exists():
            sys.exit(f"take the look's own picture first (make_wardrobe.py {name} {look}, then take {look} N)")
        states = wanted[2:] or [s for s in mouth_states(name) if s != "calm"]
        look_states(name, look, states)
        return
    if wanted[:1] == ["take"] and len(wanted) == 4:          # take <look> <state|all> N
        look, which, n = wanted[1], wanted[2], int(wanted[3])
        folder = CHARACTERS / name / "wardrobe" / look / "seeds"
        folder.mkdir(parents=True, exist_ok=True)
        src = ROOT / "logs" / "wardrobe" / name / look
        for state in ([s for s in mouth_states(name) if s != "calm"] if which == "all" else [which]):
            shutil.copy(src / f"{state}_{n}.png", folder / f"{state}.png")
        shutil.copy(CHARACTERS / name / "wardrobe" / f"{look}.png", folder / "calm.png")
        print(f"{look}: {which} from candidate {n}, into {folder}")
        return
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
