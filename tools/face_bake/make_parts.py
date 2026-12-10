"""Make a character's face parts from her base picture with the local Qwen image editor.

Each part is one edit of a band of her base picture (characters/<name>/base.png): the eyes, or the mouth, asked in
words: close the eyes, open the mouth. Qwen redraws what it is given and may shift it by a few pixels, so every edit is
moved back onto the base (the shift with the least difference, found by search), put back into the picture, and the
face area (`face_box` in characters/<name>/face.json) is kept as characters/<name>/<part>.png. bake.py cuts the parts.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_parts.py <name> [part ...]
With no part names it makes every part that is missing; name parts to make them again. Needs the image service
(text_to_image_comfyui) running at http://127.0.0.1:8191.
"""

import json
import pathlib
import sys
import time
import urllib.request
import uuid

import numpy as np
from PIL import Image

SERVICE = "http://127.0.0.1:8191"
HERE = pathlib.Path(__file__).parent
CHARACTERS = HERE / "characters"
TRIES = 3            # edits asked for at most, per part
MAX_SHIFT = 8         # px: an edit moved further than this redrew the picture, not just the part
MAX_CHANGED = 0.25    # an edit that changed more of its band than this redrew more than the part
KEEP = " Change nothing else: the same face, hair, colours, line art, position and framing."

# name: what to ask for. The eye parts are cut into the left and right eye by bake.py.
PARTS = {
    "eyes_closed": "Close both of her eyes gently, as in the middle of a blink: the eyelids down, the eyelashes resting.",
    "eyes_half": "Make both of her eyes half closed: the upper eyelids lowered halfway, as in the middle of a blink.",
    "eyes_happy": "Make her eyes closed in a happy smile, each eye a curved line bending upwards.",
    "eyes_wide": "Make her eyes wide open in surprise, the eyebrows raised high.",
    "eyes_left": "Make her look towards the left edge of the picture: both irises moved to the left side of her eyes. Her head does not turn.",
    "eyes_right": "Make her look towards the right edge of the picture: both irises moved to the right side of her eyes. Her head does not turn.",
    "eyes_up": "Make her look upwards: both irises moved up in her eyes. Her head does not move.",
    "eyes_down": "Make her look downwards: both irises moved down in her eyes, the eyelids a little lowered. Her head does not move.",
    "eyes_sad": "Make her eyes sad: the eyebrows raised at their inner ends, the eyes a little teary.",
    "eyes_annoyed": "Make her eyes narrowed and annoyed: the eyebrows lowered and angled down towards her nose.",
    # Not a state of its own: bake_board.py fills the eye's opening with these whites and moves her own irises over them
    "eyes_blank": "Remove the irises and pupils from both of her eyes, leaving only the plain white of each eye, softly shaded "
                  "under the upper eyelid. The eyelids, eyelashes and eyebrows stay exactly as they are.",
    "mouth_a": "Open her mouth a little, as if saying 'ah'.",
    "mouth_talk": "Open her mouth wider, as if in the middle of saying something.",
    "mouth_o": "Make her mouth a small round 'o' of surprise.",
    "mouth_laugh": "Make her laugh with her mouth open wide, showing her upper teeth.",
    "mouth_frown": "Change her mouth to a small sad frown.",
    "mouth_pout": "Make her pout: lips pressed together and pushed forward, a little sulky.",
}


def request(method, path, body=None, headers=None):
    req = urllib.request.Request(SERVICE + path, data=body, method=method, headers=headers or {})
    with urllib.request.urlopen(req, timeout=600) as r:
        return r.read()


def upload(path):
    b = uuid.uuid4().hex
    head = (f"--{b}\r\nContent-Disposition: form-data; name=\"image\"; filename=\"face_{path.parent.name}_{path.name}\"\r\n"
            f"Content-Type: image/png\r\n\r\n").encode()
    tail = (f"\r\n--{b}\r\nContent-Disposition: form-data; name=\"type\"\r\n\r\ninput\r\n"
            f"--{b}\r\nContent-Disposition: form-data; name=\"overwrite\"\r\n\r\ntrue\r\n--{b}--\r\n").encode()
    r = json.loads(request("POST", "/upload/image", head + path.read_bytes() + tail,
                           {"Content-Type": f"multipart/form-data; boundary={b}"}))
    return (r["subfolder"] + "/" if r.get("subfolder") else "") + r["name"]


def edit(input_name, prompt):
    body = json.dumps({"workflow": "qwen-image-2.1-edit",
                       "parameters": {"input_image": input_name, "prompt": prompt + KEEP}}).encode()
    job = json.loads(request("POST", "/project/generate", body, {"Content-Type": "application/json"}))
    url = (job.get("job_url") or f"/project/jobs/{job['job_id']}").replace(SERVICE, "")
    while True:
        state = json.loads(request("GET", url))
        if state["state"] in ("succeeded", "failed"):
            break
        time.sleep(2)
    if state["state"] == "failed":
        raise RuntimeError(json.dumps(state)[:800])
    out = state["outputs"][0]["url"].replace(SERVICE, "")
    return Image.open(__import__("io").BytesIO(request("GET", out))).convert("RGB")


def align(base, img):
    """The edit moved back onto the base: the integer shift that leaves the least difference, among those within 6 px
    and those within 3 px of the phase correlation's guess (up to 24 px)."""
    b = np.asarray(base).astype(np.int16)
    e = np.asarray(img.resize(base.size, Image.LANCZOS) if img.size != base.size else img).astype(np.int16)
    F = np.fft.fft2(b.mean(2)) * np.conj(np.fft.fft2(e.mean(2)))
    r = np.fft.ifft2(F / (np.abs(F) + 1e-6)).real
    gy, gx = np.unravel_index(np.argmax(r), r.shape)
    gy, gx = (gy - r.shape[0] if gy > r.shape[0] // 2 else gy), (gx - r.shape[1] if gx > r.shape[1] // 2 else gx)
    if max(abs(gx), abs(gy)) > 24:     # a far match is the texture of hair repeating, not the edit moving
        gx = gy = 0
    m = 8 + max(abs(gx), abs(gy)) + 6
    best = None
    candidates = {(gx + i, gy + j) for i in range(-3, 4) for j in range(-3, 4)}
    candidates |= {(i, j) for i in range(-6, 7) for j in range(-6, 7)}
    for dx, dy in sorted(candidates):
        s = np.roll(np.roll(e, dy, 0), dx, 1)
        score = (np.abs(b - s).max(2)[m:-m, m:-m] > 24).mean()
        if best is None or score < best[0]:
            best = (score, dx, dy)
    _, dx, dy = best
    return Image.fromarray(np.roll(np.roll(e, dy, 0), dx, 1).astype(np.uint8)), dx, dy, best[0]


def band(face, size, part):
    """The band of the picture Qwen is given for a part: the eyes, or the mouth with room around it. Given the whole
    picture, Qwen turned her head when asked to look aside; given only this band it moves only what it is asked to."""
    regions, margin = (["eyeL", "eyeR"], 48) if part.startswith("eyes") else (["mouth"], 96)
    boxes = [face["regions"][r] for r in regions]
    x0, y0 = min(b[0] for b in boxes) - margin, min(b[1] for b in boxes) - margin
    w = -(-(max(b[2] for b in boxes) + margin - x0) // 32) * 32   # Qwen gives sizes in steps of 32
    h = -(-(max(b[3] for b in boxes) + margin - y0) // 32) * 32
    x0, y0 = max(0, min(x0, size[0] - w)), max(0, min(y0, size[1] - h))
    return x0, y0, x0 + w, y0 + h


def main():
    folder = CHARACTERS / sys.argv[1]
    face = json.loads((folder / "face.json").read_text(encoding="utf-8"))
    names = sys.argv[2:] or [n for n in PARTS if not (folder / f"{n}.png").exists()]
    base = Image.open(folder / "base.png").convert("RGB")
    uploaded = {}
    for name in names:
        t = time.time()
        box = band(face, base.size, name)
        if box not in uploaded:
            tmp = folder / f"_band_{name.split('_')[0]}.png"
            base.crop(box).save(tmp)
            uploaded[box] = upload(tmp)
            tmp.unlink()
        tries = []
        for _ in range(TRIES):   # an edit that moved or redrew too much is asked for again; the best is kept
            img, dx, dy, rest = align(base.crop(box), edit(uploaded[box], PARTS[name]))
            tries.append((rest + (max(abs(dx), abs(dy)) > MAX_SHIFT), img, dx, dy, rest))
            if max(abs(dx), abs(dy)) <= MAX_SHIFT and rest <= MAX_CHANGED:
                break
        _, img, dx, dy, rest = min(tries, key=lambda t: t[0])
        whole = base.copy()
        whole.paste(img, box[:2])
        whole.crop(tuple(face["face_box"])).save(folder / f"{name}.png")
        print(f"{name}: shift dx={dx} dy={dy}, {100 * rest:.1f}% of the band differs, {len(tries)} tries, "
              f"{time.time() - t:.0f} s", flush=True)


if __name__ == "__main__":
    main()
