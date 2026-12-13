"""Make a character's seed pictures: her calm picture edited by the local Qwen image editor into each state of her face.

Her calm picture (characters/<name>/seeds/calm.png) is the start: Qwen redraws a picture of her upright, calm and on
white, a few times, into logs/seeds/<name>/ with a sheet of them, and `calm N` takes the one you pick (its seed's crop,
her head and shoulders, is the top square of the picture unless seeds.json says otherwise), and drops what was made
from the calm picture before it (her seeds). `calm --from PICTURE ...`
starts from pictures drawn by her LoRA route: each is cut to her head and shoulders, square, and doubled by the anime
upscaler first, so her face fills the seed (a LoRA picture of her whole upper body leaves her face too small for the
board's largest layout). With no pictures, `calm` starts from her base picture (make_base.py): a character with no LoRA
(Xiaoman, whose look comes only from her own pictures). Take one that shows her whole head and her upper
torso, nothing of her cut by the picture's top or sides: a cut shows on the screen as her picture cut off, and
make_layers.py stops on one. Each state here is one edit of it that
changes only her face. make_layers.py splits every seed into layers, and her layer set takes from each seed the parts
that state changes, so the seeds must line up: each edit is moved back onto the calm picture (image_service.align), and
one that changed more than her face is asked again.

`extend` makes her calm picture larger, for one that cuts her at its sides or has too little of her below her chin:
Qwen continues it EXTEND px at each side and at the bottom, to a square, and the calm picture's own pixels are put back
over their place, so her face is the one taken. Her seeds made from the smaller picture go with it.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_seeds.py <name> [state ... | extend | calm [N | --from PICTURE ...]]
With no states it makes every one that is missing; name states to make them again, each with seeds after the one it
was made with (seeds.json keeps them), so it comes out different. Needs the image service
(text_to_image_comfyui) running at http://127.0.0.1:8191.
"""

import io
import json
import pathlib
import sys
import time

from image_service import CHARACTERS, align, request, upload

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
    # ADR-008's emotions, as probed on every girl
    "angry": "Make her angry: eyebrows sharply lowered and drawn together in a V, eyes narrowed in a fierce glare at the "
             "viewer, mouth in a tight frown showing clenched teeth.",
    "sultry": "Give her a sultry, seductive look: upper eyelids lowered halfway, gazing at the viewer, a soft knowing "
              "smile with lips slightly parted, a light blush on her cheeks.",
    "flushed": "Make her flustered and breathless: a deep blush across her cheeks, eyes moist and half-lidded, eyebrows "
               "tilted up in the middle, her mouth slightly open as if panting.",
    "tease": "Make her tease playfully: her right eye winking shut, the tip of her tongue sticking out, a mischievous smile.",
    # the owner's reference for 嫌弃 in words (the picture itself is not given to Qwen); toned down by THEN
    "disgust": "Make her look down at the viewer with disgust and embarrassment, as at something gross: her eyes "
               "narrowed, the upper eyelids heavy and lowered, the lower eyelids pushed up in a squint, small pupils "
               "looking down at the viewer; her eyebrows drawn together and pressed down in the middle; a strong red "
               "blush across her cheeks and the bridge of her nose; a dark shadow cast over the upper half of her face, "
               "down to her cheeks; her teeth clenched in a small grimace, the corners of her mouth pulled down.",
    # the classic anime kiss face in words: drawn too large and vivid here, made smaller and paler by THEN
    "kiss": "Make her pucker her lips for a kiss, the classic anime kiss face: her lips pushed forward into a large, "
            "rounded pucker filled with soft pink, taller than it is wide, about as big as her mouth is when she is "
            "surprised, clearly visible. Her eyes gently closed and relaxed, a light blush on her cheeks.",
}
# A state Qwen draws too strongly, edited again relatively (it does not follow a size or strength given outright), or
# with something to take out: the second edit's prompt, how far its seed is from the first's, and the words it keeps
# (KEEP unless given)
THEN = {
    "disgust": ("Make her eyebrows much less slanted, not angry: only slightly knitted together and raised a little in "
                "the middle, as in disgust, not rage. Make her blush a little lighter. Keep her narrowed, squinting eyes "
                "looking down at the viewer, her clenched teeth and the rest of her face exactly as they are.", 100),
    "kiss": ("Make her puckered lips about a third smaller and their colour much paler, a soft pink close to her skin "
             "tone, matte, not glossy, drawn as gently as the rest of her face. Keep the kiss pucker's shape, her closed "
             "eyes and her blush as they are.", 300),
    # "moist eyes" drew tear and sweat drops on her cheek, which show as marks by her mole on the board (the owner's pick)
    "flushed": ("Remove the small tear drops and sweat drops from her face: the white drops on her cheek below her eye "
                "and near her beauty mark. Keep her beauty mark. Change nothing else: keep her blush, her moist "
                "half-lidded eyes, her eyebrows, her open mouth, her face, her head's position, angle and size, her "
                "hair, her clothes, the art style and line work, and the plain white background exactly the same.",
                688, ""),
}
FIRST_SEED = {"disgust": 20261816, "kiss": 20261416}   # the probes' seeds the owner picked for these
EXTEND_PROMPT = ("Extend this picture into the plain empty margins on the left, right and bottom: continue whatever of "
                 "her reaches the edges (her hair, ears, shoulders, sleeves and outfit), her upper body continuing down, "
                 "on the same plain light background. Do not change anything already in the picture: keep her face, "
                 "hair, ears, headdress, outfit, pose, art style and colours exactly the same.")
CALM = ("Redraw this same girl facing the viewer straight on: head upright and level, centred, shoulders square, both "
        "eyes fully open looking straight at the viewer and clear of her bangs, a calm neutral face, relaxed eyebrows, "
        "her mouth gently closed, not smiling. Keep {keep}, the same framing, and the same anime art style, line work and "
        "colours. Plain pure white background.")
CALM_TRIES = 6
CALM_TRIES_EACH = 2   # tries per picture, for `calm --from`
EXTEND = 96           # px `extend` adds at each side; at the bottom, what makes the picture square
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


def extend(folder):
    """Her calm picture larger: on a larger plain canvas, continued by Qwen, moved back onto it, and the calm picture put
    back over its own place, its edges fading into Qwen's continuation where it continues them (not at the top). Her
    seeds made from the smaller picture go; the crop is the whole picture."""
    import numpy as np
    from PIL import Image
    calm = Image.open(folder / "calm.png").convert("RGB")
    a = np.asarray(calm)
    bg = tuple(int(v) for v in np.median(np.concatenate([a[:40, :40], a[:40, -40:]]).reshape(-1, 3), axis=0))
    W, H = calm.size
    side, bottom = EXTEND, max(W + 2 * EXTEND - H, EXTEND)
    padded = Image.new("RGB", (W + 2 * side, H + bottom), bg)
    padded.paste(calm, (side, 0))
    padded.save(folder / "extend_padded.png")
    source = upload(folder / "extend_padded.png")
    (folder / "extend_padded.png").unlink()
    img, dx, dy, _ = align(padded, edit(source, EXTEND_PROMPT, SEED, keep=""))
    print(f"extend: Qwen's picture moved {dx},{dy} px back onto hers")
    m = np.ones((H, W), np.float32)
    ramp = np.minimum(np.arange(W) / FEATHER, 1)
    m *= np.minimum(ramp, ramp[::-1])[None, :]
    m *= np.minimum(np.arange(H)[::-1] / FEATHER, 1)[:, None]
    out = np.asarray(img).astype(np.float32)
    region = out[:H, side:side + W]
    out[:H, side:side + W] = region * (1 - m[..., None]) + a * m[..., None]
    for p in folder.glob("*.png"):
        p.unlink()
    big = Image.fromarray(out.round().astype(np.uint8))
    big.save(folder / "calm.png")
    (folder / "seeds.json").write_text(json.dumps({"crop": [0, 0, big.width, big.height]}, indent=1) + "\n",
                                       encoding="utf-8")
    print(f"extend: her calm picture is {big.width}x{big.height}; make her seeds again")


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
        # Her seeds and their crop were made from the calm picture she had: they go with it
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
    if wanted == ["extend"]:
        extend(folder)
        return
    wanted = wanted or None
    calm = Image.open(folder / "calm.png").convert("RGB")
    source = upload(folder / "calm.png")
    spec_path = folder / "seeds.json"
    spec = json.loads(spec_path.read_text(encoding="utf-8"))
    used = spec.setdefault("seeds", {})      # the seed each state's picture was made with
    for state in wanted or [s for s in STATES if not (folder / f"{s}.png").exists()]:
        # Made again, a state starts after the seed it had: the same seed would draw the same picture
        first = FIRST_SEED.get(state, SEED)
        start = used[state] + 1 if state in used else first + TRIES if (folder / f"{state}.png").exists() else first
        for seed in range(start, start + TRIES):
            img = edit(source, STATES[state], seed)
            if state in THEN:
                img.save(folder / "_first.png")
                then = upload(folder / "_first.png")
                (folder / "_first.png").unlink()
                img = edit(then, THEN[state][0], seed + THEN[state][1], *THEN[state][2:])
            img, dx, dy, changed = align(calm, img)
            print(f"{state}: seed {seed}, moved {dx},{dy} px, changed {changed:.1%}")
            if changed <= MAX_CHANGED:
                img.save(folder / f"{state}.png")
                used[state] = seed
                spec_path.write_text(json.dumps(spec, indent=1) + "\n", encoding="utf-8")
                break
        else:
            print(f"{state}: every edit changed more than her face; none kept")


if __name__ == "__main__":
    main()
