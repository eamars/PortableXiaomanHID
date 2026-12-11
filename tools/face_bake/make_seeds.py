"""Make a character's seed pictures: her calm picture edited by the local Qwen image editor into each state of her face.

Her calm picture (characters/<name>/seeds/calm.png) is the start: Qwen redraws a picture of her upright, calm and on
white, a few times, into logs/seeds/<name>/ with a sheet of them, and `calm N` takes the one you pick (its seed's crop,
her head and shoulders, is the top square of the picture unless seeds.json says otherwise), and drops what was made
from the calm picture before it (her seeds, her wide picture). `calm --from PICTURE ...`
starts from pictures drawn by her LoRA route: each is cut to her head and shoulders, square, and doubled by the anime
upscaler first, so her face fills the seed (a LoRA picture of her whole upper body leaves her face too small for the
board's largest layout). With no pictures, `calm` starts from her base picture (make_base.py): a character with no LoRA
(Xiaoman, whose look comes only from her own pictures). Take one that shows her whole head with room above it: a
headdress or hair cut by the picture's top edge shows on the screen as her picture cut off (make_layers.py stops on
one). Each state here is one edit of it that
changes only her face. make_layers.py splits every seed into layers, and her layer set takes from each seed the parts
that state changes, so the seeds must line up: each edit is moved back onto the calm picture (make_parts.align), and
one that changed more than her face is asked again.

`wide` is her calm picture extended by Qwen at the sides and the top (her hair and headdress where the LoRA's frame
cut them), with the calm picture itself put back over its own place: make_layers.py takes from it her picture beyond
the crop, so the board can fill the screen with her. Where the calm picture sits in it is `wide` in seeds.json.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_seeds.py <name> [state ... | wide | calm [N | --from PICTURE ...]]
With no states it makes every one that is missing; name states to make them again. `wide` is made only when named:
a character needs it only where her picture cuts her hair or headdress (DeepSeek-chan), and its prompt is written for
long hair. Needs the image service
(text_to_image_comfyui) running at http://127.0.0.1:8191.
"""

import io
import json
import pathlib
import sys
import time

from make_parts import CHARACTERS, align, request, upload

SEED = 20261215
TRIES = 3
MAX_CHANGED = 0.15    # of the picture: a good edit changes about 9% (Qwen retouches her hair a little); more redrew more than her face
KEEP = (" Change only her face. Keep her head's position, angle and size, her hair and everything she wears in it, her outfit and pose, "
        "the art style, line work and colours, and the plain white background exactly the same.")

# state: what to ask for. What each one gives her layer set is in make_layers.py (TAKES).
STATES = {
    "happy": "Give her a happy smile: her eyes closed in happy upward arcs, a wide closed-mouth smile.",
    "laugh": "Make her laugh: eyes squeezed into happy arcs, mouth wide open in a laugh showing her upper teeth and tongue.",
    "surprised": "Make her surprised: eyes wide open, eyebrows raised high, mouth open in a small round 'o'.",
    "sad": "Make her sad: eyebrows drawn up and together in the middle, her upper eyelids drooping a little, a small "
           "frown. Her head does not tilt or bow: her eyes stay exactly where they are, looking at the viewer.",
    "closed": "Close her eyes gently as if resting, with a calm closed mouth.",
    "sleepy": "Make her sleepy: both upper eyelids lowered halfway over her eyes, a calm closed mouth.",
    "pout": "Make her annoyed and pouting: eyebrows lowered and drawn together, eyes narrowed a little, lips pushed out in a pout.",
    "talk_a": "Make her speak: her mouth open in the middle of saying 'ah', showing a little of her upper teeth. Her eyes stay calm and open.",
    "talk": "Make her speak: her mouth a little open, in the middle of a word. Her eyes stay calm and open.",
    "thinking": "Make her thoughtful, pondering something pleasantly: her irises turned up and to the side as she thinks, "
                "one eyebrow raised slightly, lips softly closed with a faint curious smile. Friendly, not frowning. Her "
                "head does not tilt or turn: both eyes stay exactly where they are, level with each other, the same size "
                "and shape, open as wide as now.",
    "smile": "Give her a gentle, warm smile she could keep for a while: her eyes open and soft, the lower lids lifted a little, eyebrows relaxed, a closed-mouth smile.",
    "dizzy": "Make her dizzy and dazed, as if she had just been shaken hard: her eyes squeezed shut in a wince, eyebrows tilted up in the middle, a small wavy open mouth.",
    "shy": "Make her shy: a deep blush across her cheeks, eyebrows raised slightly in the middle, a small embarrassed smile, eyes open looking slightly to the side.",
}
WIDE = ("Extend this picture into the plain empty margins on the left, right and top: continue her long flowing hair "
        "outward where it reaches the edges, and the top of her headdress, on the same plain light background. Do not "
        "change anything already in the picture: keep her face, hair, ears, headdress, outfit, pose, art style and "
        "colours exactly the same.")
CALM = ("Redraw this same girl facing the viewer straight on: head upright and level, centred, shoulders square, both "
        "eyes fully open looking straight at the viewer and clear of her bangs, a calm neutral face, relaxed eyebrows, "
        "her mouth gently closed, not smiling. Keep {keep}, the same framing, and the same anime art style, line work and "
        "colours. Plain pure white background.")
CALM_TRIES = 6
CALM_TRIES_EACH = 2   # tries per picture, for `calm --from`
PAD = (240, 128)      # px the wide picture adds at each side and at the top
FEATHER = 24          # px over which the calm picture's own edge fades into Qwen's extension


def edit(input_name, prompt, seed, keep=KEEP):
    body = json.dumps({"workflow": "qwen-image-2.1-edit",
                       "parameters": {"input_image": input_name, "prompt": prompt + keep, "seed": seed}}).encode()
    job = json.loads(request("POST", "/project/generate", body, {"Content-Type": "application/json"}))
    url = (job.get("job_url") or f"/project/jobs/{job['job_id']}").replace("http://127.0.0.1:8191", "")
    while True:
        state = json.loads(request("GET", url))
        if state["state"] in ("succeeded", "failed"):
            break
        time.sleep(2)
    if state["state"] == "failed":
        raise RuntimeError(json.dumps(state)[:800])
    from PIL import Image
    return Image.open(io.BytesIO(request("GET", state["outputs"][0]["url"].replace("http://127.0.0.1:8191", "")))).convert("RGB")


def widen(folder):
    """The wide picture: the calm one on a larger plain canvas, extended by Qwen, moved back onto it, and the calm
    picture put back over its own place, its edges fading into the extension where Qwen continued them."""
    import numpy as np
    from PIL import Image
    calm = Image.open(folder / "calm.png").convert("RGB")
    a = np.asarray(calm)
    bg = tuple(int(v) for v in np.median(np.concatenate([a[:40, :40], a[:40, -40:]]).reshape(-1, 3), axis=0))
    W, H = calm.size
    padded = Image.new("RGB", (W + 2 * PAD[0], H + PAD[1]), bg)
    padded.paste(calm, PAD)
    padded.save(folder / "wide_padded.png")
    source = upload(folder / "wide_padded.png")
    (folder / "wide_padded.png").unlink()
    img, dx, dy, _ = align(padded, edit(source, WIDE, SEED, keep=""))
    print(f"wide: moved {dx},{dy} px")
    # The calm picture over its place, fading out over FEATHER px at the edges the extension continues (not the bottom)
    m = np.ones((H, W), np.float32)
    ramp = np.minimum(np.arange(W) / FEATHER, 1)
    m *= np.minimum(ramp, ramp[::-1])[None, :]
    m *= np.minimum(np.arange(H) / FEATHER, 1)[:, None]
    out = np.asarray(img).astype(np.float32)
    region = out[PAD[1]:, PAD[0]:PAD[0] + W]
    out[PAD[1]:, PAD[0]:PAD[0] + W] = region * (1 - m[..., None]) + a * m[..., None]
    Image.fromarray(out.round().astype(np.uint8)).save(folder / "wide.png")
    spec = json.loads((folder / "seeds.json").read_text(encoding="utf-8"))
    spec["wide"] = list(PAD)
    (folder / "seeds.json").write_text(json.dumps(spec, indent=1) + "\n", encoding="utf-8")


CLOSE_SIDE = 0.85      # her head and shoulders cut by pixels: a square this share of the picture's shorter side
CLOSE_ABOVE = 0.05     # and this share of it left above her head


def close_up(path, tmp):
    """The picture cut to her head and shoulders, square, and doubled by the anime upscaler: its name on the service.
    The service's face finder cuts around her face; where it finds none (DeepSeek-chan), the square is cut by pixels:
    from just above her head, around the middle of her head."""
    import urllib.error
    import numpy as np
    from PIL import Image
    import make_base
    image = upload(path)
    try:
        cut = make_base.job("/project/images/transform", {"image": image, "resize": {"width": 576},
                                                          "crop": {"around": "face", "framing": "head-and-shoulders",
                                                                   "aspect": "1:1"}})
    except urllib.error.HTTPError:
        a = np.asarray(Image.open(path).convert("L")) < 200                # her, on the white background
        rows = np.nonzero(a.sum(1) > 2)[0]
        side = int(min(a.shape) * CLOSE_SIDE)
        head = a[rows[0]:rows[0] + side // 4]
        cols = np.nonzero(head.any(0))[0]
        x = int(np.clip((cols[0] + cols[-1]) / 2 - side / 2, 0, a.shape[1] - side))
        y = int(np.clip(rows[0] - side * CLOSE_ABOVE, 0, a.shape[0] - side))
        cut = make_base.job("/project/images/transform", {"image": image, "resize": {"width": 576},
                                                          "crop": {"x": x, "y": y, "width": side, "height": side}})
    up = make_base.job("/project/images/upscale", {"image": cut["name"], "scale": 2, "look": "anime"})
    return make_base.upload_from(up["outputs"][0]["url"], tmp)


def calm_candidates(name, take=None, pictures=()):
    """Her calm picture, from her LoRA's pictures or else her base picture: candidates, or the one taken."""
    import shutil
    from PIL import Image, ImageDraw
    import make_base
    folder, out = CHARACTERS / name / "seeds", CHARACTERS.parents[2] / "logs" / "seeds" / name
    if take is not None:
        # Her seeds, her wide picture and their crop were made from the calm picture she had: they go with it
        folder.mkdir(parents=True, exist_ok=True)
        gone = [p.name for p in folder.glob("*.png") if p.name != "calm.png"]
        for p in folder.glob("*.png"):
            p.unlink()
        shutil.copy(out / f"calm_{take}.png", folder / "calm.png")
        w = Image.open(folder / "calm.png").width
        (folder / "seeds.json").write_text(json.dumps({"crop": [0, 0, w, w]}, indent=1) + "\n", encoding="utf-8")
        print(f"{name}: calm {take} taken" + (f"; made from the one before, gone: {', '.join(sorted(gone))}" if gone else ""))
        return
    out.mkdir(parents=True, exist_ok=True)
    prompt = CALM.format(keep=make_base.CHARACTERS[name]["keep"])
    if pictures:
        jobs = [(close_up(pathlib.Path(p), out / "_close.png"), t, pathlib.Path(p).name)
                for p in pictures for t in range(CALM_TRIES_EACH)]
    else:
        jobs = [(upload(CHARACTERS / name / "base.png"), t, "base.png") for t in range(CALM_TRIES)]
    shots = []
    for n, (source, t, picture) in enumerate(jobs):
        img = edit(source, prompt, SEED + t, keep="")
        img.save(out / f"calm_{n}.png")
        shots.append(img)
        print(f"calm {n}: from {picture}, seed {SEED + t}, {img.size}")
    h = 640
    small = [i.resize((round(i.width * h / i.height), h)) for i in shots]
    sheet = Image.new("RGB", (sum(i.width for i in small), h + 28), "white")
    x = 0
    for t, i in enumerate(small):
        sheet.paste(i, (x, 28))
        ImageDraw.Draw(sheet).text((x + 8, 6), f"calm {t}", fill="black")
        x += i.width
    sheet.save(out / "calm_sheet.png")
    print(f"candidates in {out}; take one with: make_seeds.py {name} calm N")


def main():
    from PIL import Image
    name, wanted = sys.argv[1], sys.argv[2:]
    folder = CHARACTERS / name / "seeds"
    if wanted[:1] == ["calm"]:
        if wanted[1:2] == ["--from"]:
            calm_candidates(name, pictures=wanted[2:])
        else:
            calm_candidates(name, int(wanted[1]) if len(wanted) > 1 else None)
        return
    if "wide" in wanted:                 # only for a character whose picture cuts her hair or headdress at its edges
        widen(folder)
    wanted = [w for w in wanted if w != "wide"] if wanted else None
    if wanted == []:
        return
    calm = Image.open(folder / "calm.png").convert("RGB")
    source = upload(folder / "calm.png")
    for state in wanted or [s for s in STATES if not (folder / f"{s}.png").exists()]:
        for t in range(TRIES):
            img, dx, dy, changed = align(calm, edit(source, STATES[state], SEED + t))
            print(f"{state}: moved {dx},{dy} px, changed {changed:.1%}")
            if changed <= MAX_CHANGED:
                img.save(folder / f"{state}.png")
                break
        else:
            print(f"{state}: every edit changed more than her face; none kept")


if __name__ == "__main__":
    main()
