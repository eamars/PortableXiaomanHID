"""Make a character's layer set: her seed pictures split into layers by see-through, and the parts of each kept.

Her seeds (characters/<name>/seeds/, made by make_seeds.py) are one picture of her in several states, lined up. Each is
cut to her head and shoulders (`crop` in characters/<name>/seeds/seeds.json), so see-through draws her hair at the
size of her face, and split into layers: hair, face skin, eye whites, irises, lashes, brows, mouth, clothes. Her layer
set takes from each seed what that state changes (TAKES): her body, skin and nose from the calm one; the eyes, brows or
mouth from the others. Her expressions are settings of the layers (her animation, animation.json), and the irises move
under any lids.
The calm seed is split once more uncut (`whole`), for her picture beyond the crop (the `rest` layer: her body below
her shoulders), so the board can fill the screen with her where the crop would end her.
What see-through is sent must show her whole head and her upper torso: nothing of her on its top, left or right
edge, and below her chin at least TORSO times her face's height. Her calm split is checked first, and the script stops
on a picture that fails (make_seeds.py `extend` makes hers larger).

Writes characters/<name>/layers/: one PNG per layer, cut to where it shows, and layers.json (where each sits, the
order they are drawn in, the expressions). A sheet of her expressions built from the set goes to logs/layers_<name>.png.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_layers.py <name> [state ...]
                    venv\\Scripts\\python.exe tools\\face_bake\\make_layers.py <name> --wardrobe [item ...]
`--wardrobe` splits her wardrobe's pictures (make_wardrobe.py; cut to the crop and whole) and builds each item's
layers into characters/<name>/wardrobe/<item>/ (build_wardrobe); her calm set is not touched.
Splits the seeds not split yet or split from another picture (name states to split them again), then builds the set. Splitting needs see-through
(github.com/shitagaki-lab/see-through) installed beside this repository, or where SEE_THROUGH says, with its own Python
in its venv folder; about 1.5 minutes a seed on a GPU with 16 GB free (CUDA_VISIBLE_DEVICES picks the GPU). It first
asks the image service to free its GPU memory.
"""

import hashlib
import json
import os
import pathlib
import subprocess
import sys
import urllib.request

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

import animation

HERE = pathlib.Path(__file__).parent
REPO = HERE.parents[1]
CHARACTERS = HERE / "characters"
SEE_THROUGH = pathlib.Path(os.environ.get("SEE_THROUGH", REPO.parent / "see-through"))
SERVICE = "http://127.0.0.1:8191"
SEED = 42
TRIES = 3            # splits of a seed at most, until it has every part it must give
ALPHA_FLOOR = 16     # see-through leaves faint alpha over the whole frame; below this a pixel is not part of the layer
SOLID = 64           # a piece of a layer with no pixel this opaque is see-through's noise too, however strong elsewhere

EYE = ["eyewhite", "irides", "eyelash"]
OPEN = EYE + ["eyebrow"]          # a seed with open eyes
SHUT = ["eyelash", "eyebrow"]     # a seed with closed eyes: the lashes are the closed lids
BODY = ["back hair", "neck", "topwear", "neckwear", "objects", "face", "ears", "earwear", "front hair", "headwear"]

# What each seed gives the set: its eyes ("eyes": open or shut), brows, mouth, and face skin (a blush).
TAKES = {
    "calm": {"eyes": "open", "mouth": True, "face": True, "body": True},
    "happy": {"eyes": "shut", "mouth": True, "lids": "smile"},
    "laugh": {"eyes": "shut", "mouth": True, "lids": "smile"},
    "surprised": {"eyes": "open", "mouth": True},
    "sad": {"eyes": "open", "mouth": True},
    "closed": {"eyes": "shut"},
    "sleepy": {"eyes": "open"},
    "pout": {"eyes": "open", "mouth": True},
    "talk_a": {"mouth": True},
    "talk": {"mouth": True},
    "shy": {"eyes": "open", "mouth": True, "face": True},
    "thinking": {"eyes": "open", "mouth": True},
    "dizzy": {"eyes": "shut", "mouth": True, "lids": "sign"},
    "smile": {"eyes": "open", "mouth": True},
    "angry": {"eyes": "open", "mouth": True},
    "sultry": {"eyes": "open", "mouth": True, "face": True, "lids": "smile"},
    "flushed": {"eyes": "open", "mouth": True, "face": True},
    "disgust": {"eyes": "open", "mouth": True, "face": True},
    "kiss": {"eyes": "shut", "mouth": True, "face": True, "lids": "smile"},
    "tease": {"mouth": True},                    # her eyes are wink's
}
# "lids": eyes whose lower lid is not calm's, left where Qwen drew them (anchor_eyes): "smile", her cheeks push the
# lower lid up (an eye smile, shut or heavy-lidded); "sign", her eyes are a drawn sign, not lids
# A small turn of her head, drawn by moving each layer by its depth: what is nearer the viewer moves further, the back
# of her head moves the other way (as Live2D draws a small head angle). The share of a full turn each part moves; a
# full turn is TURN_SHARE of her face's width, so every character turns alike whatever her layers' resolution; a
# state's "turn" is [across, up-down], each from -1 to 1. Larger turns are the turret's. What she wears on her head
# (a headband, a flower, ears on a band) sits on her hair and is drawn over it, so it moves as her front hair does:
# moving less, it would stay behind on the screen while her hair slides under it.
TURN_SHARE = 0.046
DEPTH = {"back_hair": -0.35, "ears": -0.25, "earwear": -0.25, "headwear": 0.55, "face": 0.3, "front_hair": 0.55,
         "eyewhite": 0.8, "iris": 0.8, "eyelash": 0.8, "brow": 0.75, "mouth": 0.75, "nose": 1.0}
IRIS = "surprised"   # whose irises are whole (wide eyes), to move under every other seed's lids
SKIN_MARGIN, SKIN_GAP = 2, 12   # how much nearer her skin's colour than her eye white's a pixel must be to be skin
EYE_MOVED = 0.25     # of her eye white's height: a state's eyes moved more than this on her face need a new seed
LID_SPAN = 0.4       # the middle share of an eye's width over which its lower lid is measured (anchor_eyes)
BODY_PARTS = {"neck", "topwear", "neckwear", "objects", "bottomwear", "handwear", "legwear", "footwear"}  # see-through's
BEHIND_BODY = {"back hair", "tail", "wings"}   # see-through's parts drawn behind her body
WHOLE = "whole"      # the calm seed split whole, not cut to her head: her picture beyond the crop ("rest")
WARDROBE = "wardrobe_"   # a wardrobe item's splits (ADR-013): wardrobe_<item>, wardrobe_<item>_whole
OVERLAP = 8          # px of the rest kept inside the crop at its sides and top, so no seam shows
BAND, FADE = 160, 48 # px at the crop's bottom the rest draws over the layers behind her face, and over which it fades in
GAP_LEVELS = 16      # how far from its background a pixel of her picture in none of the parts must be to be kept

def sheet_states(name):
    """Her expressions (her animation's, animation.json), and more for the sheet: a blink, her looks, the mouths of
    speech."""
    anim = animation.load(name)
    ex = anim["expressions"]
    calm = ex["neutral"]
    more = {"blink": {**calm, "eyeL": anim["blink"]["once"][1][0], "eyeR": anim["blink"]["once"][1][0]}}
    more.update({f"look {n}": {**calm, "gaze": l["gaze"], "turn": l["turn"]} for n, l in anim["looks"].items()})
    more.update({f"talk {m}": {**calm, "mouth": m} for m in dict.fromkeys(anim["talk"]["mouths"]) if m})
    return {**ex, **more}


def required(take):
    parts = (OPEN if take.get("eyes") == "open" else SHUT if take.get("eyes") else [])
    return parts + (["mouth"] if take.get("mouth") else []) + (["face", "back hair", "front hair"] if take.get("body") else [])


def look_state(state):
    """A look of makeup's split ("wardrobe_<look>+<state>": that state's seed made up): (look, state), else None"""
    if not state.startswith(WARDROBE) or "+" not in state:
        return None
    look, st = state[len(WARDROBE):].split("+", 1)
    return look, st


def wardrobe_needs(name, state):
    """The parts a wardrobe item's split must give: her whole head (her rest is kept where her picture is in no part
    and below her head, so a head part missing would put that part in her body), and the item itself (its top, or what
    is on her head)."""
    if look_state(state):
        return ["mouth"]
    item, whole = wardrobe_item(state)
    kind = json.loads((CHARACTERS / name / "wardrobe" / "wardrobe.json").read_text(encoding="utf-8"))[item]["kind"]
    return ["face", "back hair", "front hair"] + (["topwear"] if kind == "outfit" else [] if whole else ["headwear"])


def load(path):
    """A layer with see-through's faint alpha cleared."""
    a = np.asarray(Image.open(path).convert("RGBA")).copy()
    a[..., 3] = np.where(a[..., 3] >= ALPHA_FLOOR, a[..., 3], 0)
    return a


def box_mean(a, r):
    """Each pixel's sum over the square of radius r around it (an integral image)."""
    pad = np.pad(a, ((r + 1, r), (r + 1, r)) + ((0, 0),) * (a.ndim - 2))
    c = pad.cumsum(0).cumsum(1)
    h, w = a.shape[:2]
    return c[2 * r + 1:2 * r + 1 + h, 2 * r + 1:2 * r + 1 + w] - c[:h, 2 * r + 1:2 * r + 1 + w] \
        - c[2 * r + 1:2 * r + 1 + h, :w] + c[:h, :w]


def push_pull(rgb, weight):
    """Fill where weight is 0 from the pixels around, smoothly: average down to coarser sizes, then fill back up."""
    if min(weight.shape) <= 2 or weight.min() > 0:
        return rgb
    h, w = weight.shape
    hp, wp = h + h % 2, w + w % 2
    wpad = np.pad(weight, ((0, hp - h), (0, wp - w)))
    rpad = np.pad(rgb * weight[..., None], ((0, hp - h), (0, wp - w), (0, 0)))
    wd = wpad.reshape(hp // 2, 2, wp // 2, 2).sum((1, 3))
    rd = rpad.reshape(hp // 2, 2, wp // 2, 2, 3).sum((1, 3)) / np.maximum(wd, 1e-6)[..., None]
    coarse = push_pull(rd, np.minimum(wd, 1))
    up = coarse.repeat(2, 0).repeat(2, 1)[:h, :w]
    up = box_mean(up, 1) / 9.0
    known = weight[..., None]
    return rgb * known + up * (1 - known)


def under_hair(skin, hair):
    """Her skin under her front hair, painted from the skin around it. see-through's face layer keeps bits of the
    strands where the hair covered it, and when the hair swings or her head turns they show on her forehead."""
    skin = skin.copy()
    hidden = (hair[..., 3] > 20) & (skin[..., 3] > 0)
    hidden = box_mean(hidden.astype(np.float32), 2) > 0          # and a little around it, the strands' soft edges
    hidden &= skin[..., 3] > 0
    seen = ((skin[..., 3] > 128) & ~hidden).astype(np.float32)
    filled = push_pull(skin[..., :3].astype(np.float32), seen)
    skin[hidden, :3] = np.clip(filled[hidden], 0, 255).astype(np.uint8)
    return skin


def shows(a, least=40):
    return int((a[..., 3] > 128).sum()) >= least


def wardrobe_item(state):
    """The wardrobe item a split is of ("wardrobe_<item>" cut to the crop, "wardrobe_<item>_whole" whole), and whether
    it is whole; None for a seed's split"""
    if not state.startswith(WARDROBE):
        return None, False
    item = state[len(WARDROBE):]
    whole = item.endswith("_" + WHOLE)
    return (item[:-len(WHOLE) - 1] if whole else item), whole


def split_input(seeds, state):
    """The picture see-through splits for a state: its seed cut to the crop, or the whole calm picture; for a wardrobe
    item, its picture cut to the crop, or whole."""
    crop = json.loads((seeds / "seeds.json").read_text(encoding="utf-8"))["crop"]
    if look_state(state):
        look, st = look_state(state)
        return Image.open(seeds.parent / "wardrobe" / look / "seeds" / f"{st}.png").convert("RGB").crop(crop)
    item, whole = wardrobe_item(state)
    if item is not None:
        picture = Image.open(seeds.parent / "wardrobe" / f"{item}.png").convert("RGB")
        return picture if whole else picture.crop(json.loads((seeds / "seeds.json").read_text(encoding="utf-8"))["crop"])
    if state == WHOLE:
        return Image.open(whole_seed(seeds)[0]).convert("RGB")
    crop = json.loads((seeds / "seeds.json").read_text(encoding="utf-8"))["crop"]
    return Image.open(seeds / f"{state}.png").convert("RGB").crop(crop)


def fingerprint(picture):
    """What a split was made from: a new seed or crop makes its split stale."""
    return hashlib.sha256(repr(picture.size).encode() + picture.tobytes()).hexdigest()


def split(name, states, first=0):
    """see-through on the seeds' crops, into logs/layers/<name>/split/<state>/; a seed missing a part it must give is
    split again with the next seed. `first`: how many seeds to pass over (see-through gives the same split for the
    same seed: a split that lacked a part is made again from the next one)."""
    seeds = CHARACTERS / name / "seeds"
    work = REPO / "logs" / "layers" / name
    (work / "crops").mkdir(parents=True, exist_ok=True)
    try:
        req = urllib.request.Request(SERVICE + "/free", data=b'{"unload_models":true,"free_memory":true}',
                                     headers={"Content-Type": "application/json"})
        urllib.request.urlopen(req, timeout=30).read()
    except OSError:
        pass        # the image service is not running: its memory is free already
    todo = list(states)
    for t in range(first, first + TRIES):
        if not todo:
            break
        pictures = []
        for s in todo:
            p = work / "crops" / f"{s}.png"
            picture = split_input(seeds, s)
            picture.save(p)
            p.with_suffix(".sha256").write_text(fingerprint(picture) + "\n")   # marks its split made, once it is
            pictures.append(str(p))
        python = SEE_THROUGH / "venv" / "Scripts" / "python.exe"
        subprocess.run([str(python), str(HERE / "see_through_split.py"), str(SEE_THROUGH), str(work / "split"),
                        str(SEED + t), *pictures], check=True, env={**os.environ, "PYTHONIOENCODING": "utf-8"})
        missing = {s: [p for p in (wardrobe_needs(name, s) if s.startswith(WARDROBE) else required(TAKES.get(s, {}))) if not (work / "split" / s / f"{p}.png").exists()
                       or not shows(load(work / "split" / s / f"{p}.png"))] for s in todo}
        for s, parts in missing.items():
            if parts:
                print(f"{s}: no {', '.join(parts)} (split {t + 1})")
        todo = [s for s, parts in missing.items() if parts]
    for s in states:
        if (work / "split" / s).exists():
            (work / "split" / s / "source.sha256").write_text(fingerprint(split_input(seeds, s)) + "\n")
    for s in todo:
        print(f"{s}: still missing parts after {TRIES} splits; the set goes without them")
    return todo


def solid_pieces(a, block=4):
    """The layer without its pieces that have no solid pixel: faint specks see-through leaves far from the part, which
    would show as dots and stretch the layer's box. A soft edge is kept: it joins the solid part it borders. Pieces are
    traced on a grid of `block` px, enough for specks that sit hundreds of pixels away."""
    h, w = a.shape[:2]
    H, W = -(-h // block), -(-w // block)
    pad = np.zeros((H * block, W * block), np.uint8)
    pad[:h, :w] = a[..., 3]
    cells = pad.reshape(H, block, W, block).max(axis=(1, 3))
    alive, reached = cells > 0, cells >= SOLID
    while True:
        grown = reached.copy()
        grown[1:] |= reached[:-1]; grown[:-1] |= reached[1:]
        grown[:, 1:] |= grown[:, :-1].copy(); grown[:, :-1] |= grown[:, 1:].copy()
        grown &= alive
        if (grown == reached).all():
            break
        reached = grown
    keep = np.repeat(np.repeat(reached, block, 0), block, 1)[:h, :w]
    out = a.copy()
    out[..., 3] = np.where(keep, a[..., 3], 0)
    return out


def seen_white(white, src, face, iris, lash):
    """The eye white where her seed shows her eye open. see-through draws the whole eyeball, past the lids where the
    seed shows skin (her inner corner, under the lower lid): there it would show as a pale patch once her iris moves.
    A pixel shows skin when the seed's colour there is clearly nearest the face layer's: SKIN_MARGIN times and SKIN_GAP
    levels nearer than the white her seed shows (the middle of her eye white, clear of iris and lashes; see-through's
    eye white is its own guess at the colour) and than the iris. Where her art draws her eye whites near her skin's
    tone, few pixels are clearly either, and little is cut. Only skin joined to the skin around the eye is cut, so the
    iris's pale highlights, inside the eye, are not."""
    ys, xs = np.nonzero(white[..., 3])
    if not len(xs):
        return white
    y0, y1, x0, x1 = max(ys.min() - 2, 0), ys.max() + 3, max(xs.min() - 2, 0), xs.max() + 3
    w, sr, fa, ir, la = (a[y0:y1, x0:x1] for a in (white, src, face, iris, lash))
    dist = lambda a: np.abs(sr[..., :3].astype(np.int16) - np.asarray(a)[..., :3].astype(np.int16)).sum(-1)
    clear = (w[..., 3] > 200) & (ir[..., 3] < 16) & (la[..., 3] < 16)
    clear &= box_mean((~clear).astype(np.float32), 3) == 0                   # away from their edges
    seen = np.median(sr[clear][:, :3], axis=0) if clear.sum() >= 20 else w[..., :3]
    d_iris = np.where(ir[..., 3] > 64, dist(ir), 10 ** 4)
    near = lambda d: (SKIN_MARGIN * dist(fa) < d) & (dist(fa) + SKIN_GAP < d)
    skin = (fa[..., 3] > 128) & near(dist(seen)) & near(d_iris)
    outside = w[..., 3] == 0
    open_to, reached = skin | outside, outside.copy()
    while True:
        grown = reached.copy()
        grown[1:] |= reached[:-1]; grown[:-1] |= reached[1:]; grown[:, 1:] |= reached[:, :-1]; grown[:, :-1] |= reached[:, 1:]
        grown &= open_to
        if (grown == reached).all():
            break
        reached = grown
    cut_here = box_mean((reached & skin).astype(np.float32), 2) > 0.5
    keep = np.asarray(Image.fromarray(((~cut_here) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1))) / 255
    out = white.copy()
    out[y0:y1, x0:x1, 3] = (w[..., 3] * keep).astype(np.uint8)
    return out


def under_lid(white, lash):
    """The eye white below her upper lid. Where an eye is narrowed (sleepy, sad), see-through's eye white, or calm's
    borrowed for it, can reach above the lid her seed draws, and her iris, clipped by the white, then shows over the
    skin above the lid. In each column the upper lid is the thickest run of her lashes above the white's middle (the
    lashes hold her lid's crease too, a thin line above it): the white is cut above its middle (the lashes cover the
    rest)."""
    out = white.copy()
    lid = lash[..., 3] > 128
    for x in np.nonzero(white[..., 3].any(0))[0]:
        rows = np.nonzero(white[:, x, 3])[0]
        middle = (rows[0] + rows[-1]) // 2
        col = np.nonzero(lid[:middle + 1, x])[0]
        if not len(col):
            continue
        runs = np.split(col, np.nonzero(np.diff(col) > 1)[0] + 1)
        run = max(runs, key=len)
        out[:(run[0] + run[-1]) // 2, x, 3] = 0
    return out


def halves(a, cx):
    """A layer of both eyes (or brows) as the left one and the right one, as seen, split at the face's middle."""
    left, right = a.copy(), a.copy()
    left[:, cx:, 3] = 0
    right[:, :cx, 3] = 0
    return {"L": left, "R": right}


def one_piece(off, core, gap=8):
    """Where painted lips are, of what differs from her skin: the piece where it differs most, with what lies within `gap`
    px of it. What is apart from it is not lips: the edge of a blush, her nose. A plain mouth is not one piece: its line fades
    in the middle."""
    if not core.any():
        return core
    strong = np.asarray(Image.fromarray(np.clip(off, 0, 255).astype(np.uint8)).filter(ImageFilter.BoxBlur(gap))) * core
    y, x = np.unravel_index(strong.argmax(), strong.shape)
    near = Image.fromarray((core * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(gap + 1))
    ImageDraw.floodfill(near, (int(x), int(y)), 128)
    return np.asarray(near) == 128


def cut(src, layer, skin, grow=4, levels=14, painted=False):
    """A mouth from its seed: the seed's own pixels where they differ from her skin (its lines, lips, teeth, what is
    inside), within see-through's mouth grown by `grow` px, holes filled, with a soft edge. see-through redraws a
    mouth with a pale rim, and a closed one as pale lips, so the seed's own pixels are taken; and only what is not
    skin, since the skin round it is the seed's, a few levels off the skin the board draws under it, and would show
    as a patch. `skin`: her calm skin, in the seed's place (the seeds are lined up with it).
    `painted`: its lips are made up, all one piece."""
    region = np.asarray(Image.fromarray(((layer[..., 3] > 128) * 255).astype(np.uint8))
                        .filter(ImageFilter.MaxFilter(2 * grow + 1))) > 0
    d = src[..., :3].astype(np.int16) - skin[..., :3].astype(np.int16)
    near = region & (skin[..., 3] > 128) & (np.abs(d).max(axis=2) < 40)
    shift = np.median(d[near], axis=0) if near.sum() >= 50 else np.zeros(3)
    off = np.abs(d - shift).max(axis=2) * region
    if painted:
        off = off * one_piece(off, off > levels)
    core = Image.fromarray(((off > levels) * 255).astype(np.uint8))
    # holes in it (a light lip, a tooth's shine) filled: what the border cannot reach without crossing it
    outside = Image.new("L", (core.width + 2, core.height + 2), 0)
    outside.paste(core, (1, 1))
    ImageDraw.floodfill(outside, (0, 0), 128)
    filled = np.asarray(outside)[1:-1, 1:-1] != 128
    soft = np.clip((off - 4) / (levels - 4), 0, 1)
    a = np.maximum(np.asarray(Image.fromarray((filled * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(3))) / 255,
                   soft)
    a = np.asarray(Image.fromarray((a * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1)))
    out = src.copy()
    out[..., 3] = a
    return out


def nose(src, face, nose_layer):
    """Her nose from her seed picture: its line and highlights, where the picture differs from the face skin layer,
    inside an oval round see-through's nose layer. see-through's nose layer redraws the highlights as outlined shapes,
    and the face skin under it has no nose; the seed's skin around the nose is a little lighter than the face layer's,
    so only what differs from the skin is taken."""
    a = nose_layer[..., 3] > 128
    ys, xs = np.nonzero(a)
    if not len(xs):
        return None
    cx, cy = (xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2
    rx, ry = (xs.max() - xs.min()) * 0.9 + 12, (ys.max() - ys.min()) * 0.9 + 12
    yy, xx = np.mgrid[:src.shape[0], :src.shape[1]]
    inside = ((xx - cx) / rx) ** 2 + ((yy - cy) / ry) ** 2 < 1
    differs = np.abs(src[..., :3].astype(int) - face[..., :3].astype(int)).max(axis=2) > 14
    m = Image.fromarray(((differs & inside & (face[..., 3] > 128)) * 255).astype(np.uint8))
    m = m.filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1.5))
    out = src.copy()
    out[..., 3] = np.asarray(m)
    return out


def fill_iris(own, whole):
    """A state's iris made whole: her own iris, its top (which the upper lid hides) filled from the whole one, scaled to
    her iris's width and set on its bottom. The whole irises are drawn wide-eyed, smaller and lighter than hers, so what
    shows of the iris stays hers; the fill shows only when her eyes move. A state with no iris of its own takes the
    whole one."""
    if not (own[..., 3] > 128).any():
        return whole
    ry, rx = np.nonzero(own[..., 3] > 128)
    wy, wx = np.nonzero(whole[..., 3] > 128)
    cut = Image.fromarray(whole[wy.min():wy.max() + 1, wx.min():wx.max() + 1])
    k = (rx.max() - rx.min() + 1) / cut.width
    cut = cut.resize((max(1, round(cut.width * k)), max(1, round(cut.height * k))), Image.LANCZOS)
    filled = Image.new("RGBA", (own.shape[1], own.shape[0]))
    filled.alpha_composite(cut, (int(round((rx.min() + rx.max()) / 2 - cut.width / 2)), int(ry.max() + 1 - cut.height)))
    filled.alpha_composite(Image.fromarray(own))
    return np.asarray(filled)


def whole_seed(seeds):
    """The picture split whole, and where her calm picture sits in it."""
    return seeds / "calm.png", [0, 0]


def own_head(whole):
    """Her head in her calm picture split whole (its parts in front of her body), 0 to 1, and the split's frame."""
    frame = np.asarray(Image.open(whole / "src_img.png").convert("RGBA"))
    ys, xs = np.nonzero(frame[..., 3] > 0)
    head = np.zeros(frame.shape[:2], np.float32)
    for p in whole.glob("*.png"):
        if p.stem not in ("src_img", "src_head", "head") and p.stem not in BODY_PARTS and p.stem not in BEHIND_BODY:
            head = 1 - (1 - head) * (1 - load(p)[..., 3] / 255)
    return head, (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)


def rest_of_picture(name, whole, box, picture=None):
    """Her picture beyond the crop (her body below her shoulders), in the layer set's pixels: (x, y, RGBA), x and y may be negative. Its outline is the whole
    split's (all its parts together); its colours are the picture's own, with its background taken out of the soft
    edges. Kept outside the crop, OVERLAP px into it, and over the crop's bottom BAND, fading in: the crop cuts her
    there, and see-through, seeing only the top of her sleeves, draws hair over them. Kept too wherever the picture
    shows her body (BODY_PARTS) with nothing of her head over it (her back hair is behind it): her body never moves, and see-through draws each part
    whole, so stacked its parts can come out in an order her picture does not have (the back of a collar drawn as a
    ring over her neck), and the skin a collar leaves open is in none of them. Her picture where it is not its background
    and in none of the parts (her skin a wide neckline leaves bare: see-through gives it to no part) is kept too, below
    her head. "Her head" is her calm picture's (its whole split's parts in front of her body): what the board draws over
this, whichever picture this is; a wardrobe item's own split may call a strand over her collar front hair where her
calm one calls it back hair, and a hole there would show the collar through her hair. `picture` is the picture split
whole, if not her calm one (a wardrobe item's)."""
    if not (whole / "src_img.png").exists():
        return None
    seeds = CHARACTERS / name / "seeds"
    path, (ox, oy) = whole_seed(seeds)
    seed = np.asarray(Image.open(picture or path).convert("RGB")).astype(np.float32)
    H, W = seed.shape[:2]
    crop = json.loads((seeds / "seeds.json").read_text(encoding="utf-8"))["crop"]
    crop = [crop[0] + ox, crop[1] + oy, crop[2] + ox, crop[3] + oy]        # in the whole picture's pixels
    s = (box[2] - box[0]) / (crop[2] - crop[0])                            # layer px per whole picture px
    frame = np.asarray(Image.open(whole / "src_img.png").convert("RGBA"))
    ys, xs = np.nonzero(frame[..., 3] > 0)
    fx0, fy0, fx1, fy1 = xs.min(), ys.min(), xs.max() + 1, ys.max() + 1
    a = np.zeros(frame.shape[:2], np.float32)
    body = np.zeros_like(a)
    for p in whole.glob("*.png"):
        if p.stem not in ("src_img", "src_head", "head"):
            part = load(p)[..., 3] / 255
            a = 1 - (1 - a) * (1 - part)                                 # every part, as one outline
            if p.stem in BODY_PARTS:
                body = 1 - (1 - body) * (1 - part)
    head, own_frame = own_head(whole.parent / WHOLE)
    if head.shape != body.shape or own_frame != (fx0, fy0, fx1, fy1):
        sys.exit(f"{whole.name}: its split's frame is not her calm one's; split them alike")
    shown = body * (1 - head)                                            # her body, nothing of her head over it
    shown = np.asarray(Image.fromarray((shown[fy0:fy1, fx0:fx1] * 255).astype(np.uint8)).resize((W, H), Image.LANCZOS))
    a = solid_pieces(np.dstack([np.zeros(a.shape + (3,), np.uint8), (a * 255).astype(np.uint8)])[fy0:fy1, fx0:fx1])
    a = np.asarray(Image.fromarray(a[..., 3]).resize((W, H), Image.LANCZOS)).astype(np.float32) / 255
    bg = np.median(seed[a < 0.02], axis=0)
    # Her picture in none of the parts and not its background, nothing of her head over it: bare skin no part has
    fg = np.clip((np.abs(seed - bg).max(axis=2) - GAP_LEVELS) / GAP_LEVELS, 0, 1)
    head_r = np.asarray(Image.fromarray((head[fy0:fy1, fx0:fx1] * 255).astype(np.uint8)).resize((W, H), Image.LANCZOS)) / 255
    gap = fg * (1 - a) * (1 - head_r)
    gap = np.asarray(Image.fromarray((gap * 255).astype(np.uint8)).filter(ImageFilter.MinFilter(5))
                     .filter(ImageFilter.MaxFilter(5))).astype(np.float32) / 255   # not specks of the background
    a = np.maximum(a, gap)
    shown = np.maximum(shown, (gap * 255).astype(np.uint8))
    rgb = np.clip((seed - (1 - a[..., None]) * bg) / np.maximum(a[..., None], 0.05), 0, 255)
    w, h = round(W * s), round(H * s)
    out = np.asarray(Image.fromarray(np.dstack([rgb, a * 255]).astype(np.uint8)).resize((w, h), Image.LANCZOS)).copy()
    x, y = round(-crop[0] * s), round(-crop[1] * s)                        # where the whole picture sits in the set
    # Where it is kept: 1 outside the crop, fading to 0 inside it (OVERLAP at its sides and top, BAND at its bottom)
    cx0, cy0, cx1, cy1 = -x, -y, -x + box[2] - box[0], -y + box[3] - box[1]  # the crop in this picture's pixels
    gx, gy = np.arange(w)[None, :], np.arange(h)[:, None]
    inx = np.clip(np.minimum(gx - cx0, cx1 - 1 - gx) / OVERLAP, 0, 1)
    iny = np.clip(np.minimum((gy - cy0) / OVERLAP, (cy1 - BAND - gy) / FADE), 0, 1)
    shown = np.asarray(Image.fromarray(shown).resize((w, h), Image.LANCZOS)).astype(np.float32) / 255
    out[..., 3] = (out[..., 3] * np.maximum(1 - inx * iny, shown)).astype(np.uint8)
    ys, xs = np.nonzero(out[..., 3] >= ALPHA_FLOOR)
    if not len(xs):
        return None
    x0, y0, x1, y1 = xs.min(), ys.min(), xs.max() + 1, ys.max() + 1
    return int(x + x0), int(y + y0), out[y0:y1, x0:x1]


def build(name, out=None):
    work = REPO / "logs" / "layers" / name / "split"
    out = out or CHARACTERS / name / "layers"
    out.mkdir(parents=True, exist_ok=True)
    for f in out.glob("*.png"):
        f.unlink()
    calm = work / "calm"
    frame = np.asarray(Image.open(calm / "src_img.png").convert("RGBA"))
    ys, xs = np.nonzero(frame[..., 3] > 0)
    box = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)        # the picture inside see-through's square frame
    face = load(calm / "face.png")
    fx = np.nonzero(face[..., 3] > 128)[1]
    cx = int((fx.min() + fx.max()) / 2)

    layers = {}

    def keep(key, a):
        a = solid_pieces(a[box[1]:box[3], box[0]:box[2]])
        ys, xs = np.nonzero(a[..., 3])
        if not len(xs):
            return
        x0, y0, x1, y1 = xs.min(), ys.min(), xs.max() + 1, ys.max() + 1
        Image.fromarray(a[y0:y1, x0:x1]).save(out / f"{key}.png")
        layers[key] = [int(x0), int(y0), int(x1 - x0), int(y1 - y0)]

    parts = {}
    for part in BODY:
        # Her body is the same in every seed, but see-through draws some parts on one split and not another (her flower
        # and bow): each part from the calm seed if it has it, else from the seed where it shows most.
        found = [load(d / f"{part}.png") for d in [calm] + sorted(work.iterdir())
                 if d.name != WHOLE and not d.name.startswith(WARDROBE) and (d / f"{part}.png").exists()]
        found = [a for a in found if shows(a)]
        if found:
            chosen = found[0] if shows(load(calm / f"{part}.png")) else max(found, key=lambda a: int((a[..., 3] > 128).sum()))
            if part == "face":
                chosen = under_hair(chosen, load(calm / "front hair.png"))
            parts[part] = chosen
    if "headwear" in parts:
        # Her clothes never lie under what she wears on her head: see-through can draw a headband into her topwear too,
        # and her body does not turn, so that copy would show beside the band as her head turns
        worn = box_mean((parts["headwear"][..., 3] > 20).astype(np.float32), 3) > 0
        for part in BODY_PARTS & parts.keys():
            parts[part] = parts[part].copy()
            parts[part][worn, 3] = 0
    for part, chosen in parts.items():
        keep(part.replace(" ", "_"), chosen)
    calm_nose = load(calm / "nose.png")
    n = nose(np.asarray(Image.open(calm / "src_img.png").convert("RGBA")), face, calm_nose)
    if n is not None:
        keep("nose", n)
    irises = {}
    for state, take in TAKES.items():
        d = work / state
        if not d.exists():
            continue
        if take.get("face") and state != "calm":
            # A face state is her skin with its nose: a blush runs over the nose, so the calm nose on it is a pale patch.
            # her skin with its own nose drawn in, one layer: it fades in over her calm skin and nose as one
            skin = under_hair(load(d / "face.png"), load(calm / "front hair.png"))
            n = nose(np.asarray(Image.open(d / "src_img.png").convert("RGBA")), skin, calm_nose)
            if n is not None:
                skin = np.asarray(Image.alpha_composite(Image.fromarray(skin), Image.fromarray(n))).copy()
            # An expression colours her skin and does not reshape it: her face's outline is calm's. Where Qwen moved
            # her hair, see-through's skin reaches past it, and would show as a strip of skin through her hair
            skin[..., 3] = np.minimum(skin[..., 3], face[..., 3])
            keep(f"face_{state}", skin)
        if take.get("eyes"):
            for part in (OPEN if take["eyes"] == "open" else SHUT):
                a = load(d / f"{part}.png")
                if part == "eyewhite" and not shows(a):
                    # see-through gives no eye white for some narrowed eyes (Xiaoman's sad, sleepy, pout): her eyes are
                    # fixed on her face, so calm's whole eyeball covers this eye's opening, and seen_white cuts it to
                    # what this seed shows open
                    a = load(calm / "eyewhite.png")
                    print(f"  {state}: no eye white of its own; calm's, cut to what it shows open")
                if part == "eyewhite":
                    a = seen_white(a, np.asarray(Image.open(d / "src_img.png").convert("RGBA")), load(d / "face.png"),
                                   load(d / "irides.png"), load(d / "eyelash.png"))
                    a = under_lid(a, load(d / "eyelash.png"))
                for side, h in halves(a, cx).items():
                    if part == "irides":
                        irises[(state, side)] = h
                    else:
                        keep(f"{part}_{state}_{side}" if part != "eyebrow" else f"brow_{state}_{side}", h)
        if take.get("mouth"):
            # what is not skin of it only: it lies on calm's skin, a state with a skin of its own too, since the board
            # draws that skin only where it differs clearly from calm's (bake_board), which is not round her mouth
            keep(f"mouth_{state}", cut(np.asarray(Image.open(d / "src_img.png").convert("RGBA")), load(d / "mouth.png"), face))

    for (state, side), own in irises.items():
        whole = irises.get((IRIS, side))
        if whole is not None:
            keep(f"iris_{state}_{side}", fill_iris(own, whole))

    moves = anchor_eyes(out, layers)

    rest = rest_of_picture(name, work / WHOLE, box)
    if rest is not None:
        x, y, a = rest
        Image.fromarray(a).save(out / "rest.png")
        layers["rest"] = [x, y, a.shape[1], a.shape[0]]

    # The ears go behind the face: see-through draws the ear her hair hides too, whole, and over the face a piece of
    # it showed between her strands.
    order = (["back_hair", "neck", "topwear", "neckwear", "objects", "ears", "earwear", "rest", "face", "nose",
              "eyewhite", "iris", "eyelash", "brow", "mouth", "front_hair", "headwear"])
    turn_px = round(TURN_SHARE * layers["face"][2]) if "face" in layers else 16
    spec = {"size": [int(box[2] - box[0]), int(box[3] - box[1])], "order": order, "turn_px": turn_px, "depth": DEPTH,
            "layers": layers}
    (out / "layers.json").write_text(json.dumps(spec, indent=1), encoding="utf-8")
    print(f"{len(layers)} layers in {out}")
    return spec, moves


def build_wardrobe(name, item, out=None):
    """A wardrobe item's layers (ADR-013), from its splits, in characters/<name>/wardrobe/<item>/ with layers.json:
    an outfit, her body's parts as her calm set has them (her neck, top, what she wears at her neck, and her rest
    beyond the crop), from its own picture; an accessory, what she wears on her head. They sit where her calm set's
    layers do: every wardrobe picture is her calm picture changed, lined up with it."""
    work = REPO / "logs" / "layers" / name / "split"
    kind = json.loads((CHARACTERS / name / "wardrobe" / "wardrobe.json").read_text(encoding="utf-8"))[item]["kind"]
    d = work / (f"{WARDROBE}{item}+calm" if kind == "makeup" else f"{WARDROBE}{item}")
    out = out or CHARACTERS / name / "wardrobe" / item
    out.mkdir(parents=True, exist_ok=True)
    for f in out.glob("*.png"):
        f.unlink()
    frame = np.asarray(Image.open(d / "src_img.png").convert("RGBA"))
    ys, xs = np.nonzero(frame[..., 3] > 0)
    box = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
    size = json.loads((CHARACTERS / name / "layers" / "layers.json").read_text(encoding="utf-8"))["size"]
    if [int(box[2] - box[0]), int(box[3] - box[1])] != size:
        sys.exit(f"{item}: its split is {box[2] - box[0]} x {box[3] - box[1]}, her layer set {size[0]} x {size[1]}")
    layers = {}

    def keep(key, a):
        a = solid_pieces(a[box[1]:box[3], box[0]:box[2]])
        ys, xs = np.nonzero(a[..., 3])
        if len(xs):
            x0, y0, x1, y1 = xs.min(), ys.min(), xs.max() + 1, ys.max() + 1
            Image.fromarray(a[y0:y1, x0:x1]).save(out / f"{key}.png")
            layers[key] = [int(x0), int(y0), int(x1 - x0), int(y1 - y0)]

    if kind == "outfit":
        for part in sorted(BODY_PARTS):
            if (d / f"{part}.png").exists() and shows(load(d / f"{part}.png")):
                keep(part, load(d / f"{part}.png"))
        rest = rest_of_picture(name, work / f"{WARDROBE}{item}_{WHOLE}", box,
                               picture=CHARACTERS / name / "wardrobe" / f"{item}.png")
        if rest is not None:
            x, y, a = rest
            Image.fromarray(a).save(out / "rest.png")
            layers["rest"] = [x, y, a.shape[1], a.shape[0]]
    elif kind == "accessory":
        if not (d / "headwear.png").exists() or not shows(load(d / "headwear.png")):
            sys.exit(f"{item}: see-through found nothing she wears on her head in it")
        keep("headwear", load(d / "headwear.png"))
    elif kind == "makeup":
        # Each of her mouths made up, taken as her own are (make_layers.build). A look is her lips only: eyeshadow does
        # not show at the panel's size, and laid at calm's lids it draws a line over every other eye (ADR-013)
        own_face = under_hair(load(work / "calm" / "face.png"), load(work / "calm" / "front hair.png"))
        for st in sorted(p.stem for p in (CHARACTERS / name / "wardrobe" / item / "seeds").glob("*.png")):
            sd = work / f"{WARDROBE}{item}+{st}"
            keep(f"mouth_{st}", cut(np.asarray(Image.open(sd / "src_img.png").convert("RGBA")), load(sd / "mouth.png"), own_face,
                                     painted=True))
    else:
        sys.exit(f"{item}: a {kind} is not built here")
    (out / "layers.json").write_text(json.dumps({"kind": kind, "layers": layers}, indent=1), encoding="utf-8")
    print(f"{item}: {len(layers)} layers in {out} ({', '.join(layers)})")


def compose(folder, spec, state, background=(255, 255, 255)):
    """Her picture in one state, drawn from the layer set as the board would."""
    W, H = spec["size"]
    L = spec["layers"]

    def get(key):
        if key not in L:
            return None
        c = np.zeros((H, W, 4), np.uint8)
        x, y, w, h = L[key]
        c[y:y + h, x:x + w] = np.asarray(Image.open(folder / f"{key}.png"))
        return c

    tx, ty = state.get("turn", [0, 0])

    def over(canvas, a, part=None):
        if a is None:
            return
        k = DEPTH.get(part, 0) * spec["turn_px"]
        dx, dy = int(round(tx * k)), int(round(ty * k * 0.6))
        canvas.alpha_composite(Image.fromarray(a), (max(dx, 0), max(dy, 0)), (max(-dx, 0), max(-dy, 0)))

    def iris(side, eye):
        """The state's iris moved by the gaze (a share of the eye white's width and height) and clipped by its eye white."""
        white, img = get(f"eyewhite_{eye}_{side}"), get(f"iris_{eye}_{side}")
        if white is None or img is None:
            return None
        ey, ex = np.nonzero(white[..., 3] > 128)
        gx, gy = state.get("gaze", [0, 0])
        dx, dy = gx * (ex.max() - ex.min()), gy * (ey.max() - ey.min())
        moved = np.asarray(ImageChops.offset(Image.fromarray(img), int(round(dx)), int(round(dy)))).copy()
        moved[..., 3] = np.minimum(moved[..., 3], white[..., 3])
        return moved

    c = Image.new("RGBA", (W, H), (*background, 255))
    for part in spec["order"]:
        if part == "rest":
            continue                  # her picture beyond the crop: the sheet shows her head
        if part in ("face", "nose"):
            over(c, get(part) if state["face"] == "calm" else get(f"{part}_{state['face']}"), part)
        elif part in ("eyewhite", "eyelash"):
            for side, eye in (("L", state["eyeL"]), ("R", state["eyeR"])):
                over(c, get(f"{part}_{eye}_{side}"), part)
        elif part == "iris":
            for side, eye in (("L", state["eyeL"]), ("R", state["eyeR"])):
                over(c, iris(side, eye), part)
        elif part == "brow":
            for side in "LR":
                over(c, get(f"brow_{state['brows']}_{side}"), part)
        elif part == "mouth":
            over(c, get(f"mouth_{state['mouth']}"), part)
        else:
            over(c, get(part), part)
    return c.convert("RGB")


def sheet(name, spec, folder=None):
    folder = folder or CHARACTERS / name / "layers"
    states = sheet_states(name)
    face = spec["layers"]["face"]
    x, y, w, h = face
    box = (max(0, x - w // 3), max(0, y - h // 6), min(spec["size"][0], x + w + w // 3), min(spec["size"][1], y + h + h // 8))
    tw = 300
    th = round(tw * (box[3] - box[1]) / (box[2] - box[0]))
    cols = 6
    rows = -(-len(states) // cols)
    s = Image.new("RGB", (tw * cols, (th + 18) * rows), "white")
    d = ImageDraw.Draw(s)
    for i, (label, st) in enumerate(states.items()):
        im = compose(folder, spec, st).crop(box).resize((tw, th), Image.LANCZOS)
        px, py = (i % cols) * tw, (i // cols) * (th + 18)
        s.paste(im, (px, py + 18))
        d.text((px + 4, py + 3), label, fill="black")
    path = REPO / "logs" / f"layers_{name}{'_draft' if folder != CHARACTERS / name / 'layers' else ''}.png"
    s.save(path)
    print(path)


def lower_lid(a, x0, x1):
    """The lowest opaque row of each column x0..x1 of a layer, NaN where the column is empty."""
    m = a[..., 3] > 128
    rows = np.where(m.any(0), m.shape[0] - 1 - np.argmax(m[::-1], 0), -1).astype(float)
    rows[rows < 0] = np.nan
    return rows[x0:x1]


def anchor_eyes(folder, layers):
    """Her eye sockets are fixed on her face: a state opens, narrows, shuts or turns her eyes, but does not move them.
    Qwen's edit can move them (it tilts her head a little), so each state's eye (white, iris, lashes) is moved back so
    that its lower lid sits on calm's, and the brow on that side by as much: what moved there was her head. Open eyes
    are measured by the eye white's lower edge; shut ones (closed: the upper lid come down onto the lower) by the lashes'
    lower edge, against calm's lower lid (its eye white's lower edge, or its lower lashes where they are drawn below
    it); both over the middle LID_SPAN of the eye. A state whose TAKES name its "lids" (an eye smile, a drawn sign) is
    left as drawn. Returns {(state, side): px moved down}."""
    imgs = {}

    def get(key):
        if key not in imgs:
            imgs[key] = np.asarray(Image.open(folder / f"{key}.png"))
        return imgs[key]

    def lid(key, x0, x1):
        """The lower edge over frame columns x0..x1, in frame px."""
        x, y, w, h = layers[key]
        a = np.full(x1 - x0, np.nan)
        lo, hi = max(x0, x), min(x1, x + w)
        if hi > lo:
            a[lo - x0:hi - x0] = lower_lid(get(key), lo - x, hi - x) + y
        return a

    moves = {}
    for state, take in TAKES.items():
        eyes = take.get("eyes")
        if state == "calm" or not eyes or take.get("lids"):
            continue
        part = "eyewhite" if eyes == "open" else "eyelash"
        for side in "LR":
            key, white = f"{part}_{state}_{side}", f"eyewhite_calm_{side}"
            if key not in layers or white not in layers:
                continue
            x, _, w, _ = layers[white]
            x0, x1 = int(x + w * (1 - LID_SPAN) / 2), int(x + w * (1 + LID_SPAN) / 2)
            calm = lid(white, x0, x1)
            if eyes == "shut" and f"eyelash_calm_{side}" in layers:
                calm = np.fmax(calm, lid(f"eyelash_calm_{side}", x0, x1))
            d = calm - lid(key, x0, x1)
            if np.isnan(d).all():
                continue
            dy = int(round(float(np.nanmedian(d))))
            moves[(state, side)] = dy
            for k in (f"eyewhite_{state}_{side}", f"iris_{state}_{side}", f"eyelash_{state}_{side}",
                      f"brow_{state}_{side}"):
                if k in layers:
                    layers[k][1] += dy
    return moves


CUT_PX = 8      # solid pixels of her on an edge of what see-through is sent that make a cut
TORSO = 0.75    # her upper torso: at least this many times her face's height below her chin


def cut_off(work):
    """What is wrong with the picture her calm split was made from, in words: her cut by its top or sides (a cut shows
    on the screen as her picture cut off, whatever room the board leaves), or too little of her below her chin. The
    bottom may cut her body below her upper torso."""
    wrong = []
    for p in sorted((work / "calm").glob("*.png")):
        if p.stem in ("src_img", "src_head", "head"):
            continue
        a = np.asarray(Image.open(p))[..., 3] > 128
        edges = [e for e, row in (("top", a[0]), ("left", a[:, 0]), ("right", a[:, -1])) if row.sum() >= CUT_PX]
        if edges:
            wrong.append(f"her {p.stem} is cut by the {' and '.join(edges)}")
        if p.stem == "face":
            rows = np.nonzero(a.any(1))[0]
            if len(rows) and a.shape[0] - rows[-1] < TORSO * (rows[-1] - rows[0]):
                wrong.append(f"below her chin is {(a.shape[0] - rows[-1]) / (rows[-1] - rows[0]):.2f} of her face's "
                             f"height, under {TORSO}")
    return wrong


def main_wardrobe(name, items):
    """`--wardrobe [item ...]`: each wardrobe item (every one in wardrobe.json with none named) split, cut to the
    crop and whole, if not split from its picture yet, and its layers built"""
    seeds = CHARACTERS / name / "seeds"
    work = REPO / "logs" / "layers" / name / "split"
    spec = json.loads((CHARACTERS / name / "wardrobe" / "wardrobe.json").read_text(encoding="utf-8"))
    items = items or [i for i, v in spec.items() if v["kind"] in ("outfit", "accessory", "makeup") and not v.get("own")]

    looks_unmade = [i for i in items if spec[i]["kind"] == "makeup"
                    and not list((CHARACTERS / name / "wardrobe" / i / "seeds").glob("*.png"))]
    for i in looks_unmade:
        print(f"{i}: no expressions made up yet (make_wardrobe.py {name} {i} --states, then take): left out")
    items = [i for i in items if i not in looks_unmade]

    def splits_of(i):                       # an outfit or accessory: its picture cut and whole; a look: each state
        if spec[i]["kind"] == "makeup":
            return [f"{WARDROBE}{i}+{p.stem}" for p in sorted((CHARACTERS / name / "wardrobe" / i / "seeds").glob("*.png"))]
        return [f"{WARDROBE}{i}", f"{WARDROBE}{i}_{WHOLE}"]
    def lacking(s):                         # a part it must give that its split has not
        return any(not (work / s / f"{p}.png").exists() or not shows(load(work / s / f"{p}.png"))
                   for p in wardrobe_needs(name, s))
    todo = [s for i in items for s in splits_of(i)
            if not (work / s / "source.sha256").exists()
            or (work / s / "source.sha256").read_text().strip() != fingerprint(split_input(seeds, s)) or lacking(s)]
    print("to split:", ", ".join(todo) or "none")
    again = [s for s in todo if (work / s / "source.sha256").exists()      # split from this picture before
             and (work / s / "source.sha256").read_text().strip() == fingerprint(split_input(seeds, s))]
    fresh = [s for s in todo if s not in again]
    left = (split(name, fresh) if fresh else []) + (split(name, again, first=1) if again else [])
    if left:
        sys.exit(f"{', '.join(left)}: a part is still missing; make that picture again (make_wardrobe.py)")
    for i in items:
        build_wardrobe(name, i)


def main():
    if "--wardrobe" in sys.argv:
        main_wardrobe(sys.argv[1], [a for a in sys.argv[2:] if a != "--wardrobe"])
        return
    draft = "--draft" in sys.argv
    name, named = sys.argv[1], [a for a in sys.argv[2:] if a != "--draft"]
    work = REPO / "logs" / "layers" / name / "split"
    seeds = CHARACTERS / name / "seeds"
    def stale(s):
        made, sent = work / s / "source.sha256", work.parent / "crops" / f"{s}.png"
        if made.exists():
            return made.read_text().strip() != fingerprint(split_input(seeds, s))
        # a split from before fingerprints: the picture it was sent is kept in crops/
        return not (work / s).exists() or not sent.exists() or \
            fingerprint(Image.open(sent).convert("RGB")) != fingerprint(split_input(seeds, s))
    todo = named or [s for s in [*TAKES, WHOLE] if (seeds / f"{'calm' if s == WHOLE else s}.png").exists() and stale(s)]
    if "calm" in todo:                   # first, so a picture that cuts her stops the script before the other splits
        split(name, ["calm"])
        todo.remove("calm")
    wrong = cut_off(work)
    if wrong:
        sys.exit(f"{name}: what see-through is sent must show her whole head and upper torso: {'; '.join(wrong)}. "
                 f"Make her calm picture larger (make_seeds.py {name} extend) or draw it again, then her seeds")
    if todo:
        split(name, todo)
    out = REPO / "logs" / "layers" / name / "draft" if draft else None
    spec, moves = build(name, out)
    sheet(name, spec, out)
    L = spec["layers"]
    for (state, side), dy in sorted(moves.items()):
        print(f"  {state} {'left' if side == 'L' else 'right'} eye moved {abs(dy)} px {'down' if dy > 0 else 'up'} onto calm's lower lid"
              if dy else f"  {state} {'left' if side == 'L' else 'right'} eye in place")
    far = [f"{s} ({'left' if side == 'L' else 'right'} eye)" for (s, side), dy in moves.items()
           if abs(dy) > EYE_MOVED * L[f"eyewhite_calm_{side}"][3]]
    if far:
        print(f"Her eyes had moved far on her face in: {', '.join(far)}. Make those seeds again (make_seeds.py).")


if __name__ == "__main__":
    main()
