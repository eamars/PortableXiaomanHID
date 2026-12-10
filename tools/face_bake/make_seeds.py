"""Make a character's seed pictures: her calm picture edited by the local Qwen image editor into each state of her face.

Her calm picture (characters/<name>/seeds/calm.png) is the start: drawn by her LoRA route, front on, on white, and
straightened by Qwen so her head is upright and both eyes are clear of her hair. Each state here is one edit of it that
changes only her face. make_layers.py splits every seed into layers, and her layer set takes from each seed the parts
that state changes, so the seeds must line up: each edit is moved back onto the calm picture (make_parts.align), and
one that changed more than her face is asked again.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_seeds.py <name> [state ...]
With no states it makes every one that is missing; name states to make them again. Needs the image service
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
KEEP = (" Change only her face. Keep her head's position, angle and size, her hair, flower and bow, her outfit and pose, "
        "the art style, line work and colours, and the plain white background exactly the same.")

# state: what to ask for. What each one gives her layer set is in make_layers.py (TAKES).
STATES = {
    "happy": "Give her a happy smile: her eyes closed in happy upward arcs, a wide closed-mouth smile.",
    "laugh": "Make her laugh: eyes squeezed into happy arcs, mouth wide open in a laugh showing her upper teeth and tongue.",
    "surprised": "Make her surprised: eyes wide open, eyebrows raised high, mouth open in a small round 'o'.",
    "sad": "Make her sad: eyebrows drawn up and together in the middle, eyes looking down, a small frown.",
    "closed": "Close her eyes gently as if resting, with a calm closed mouth.",
    "sleepy": "Make her sleepy: both upper eyelids lowered halfway over her eyes, a calm closed mouth.",
    "pout": "Make her annoyed and pouting: eyebrows lowered and drawn together, eyes narrowed a little, lips pushed out in a pout.",
    "talk_a": "Make her speak: her mouth open in the middle of saying 'ah', showing a little of her upper teeth. Her eyes stay calm and open.",
    "talk": "Make her speak: her mouth a little open, in the middle of a word. Her eyes stay calm and open.",
    "thinking": "Make her thoughtful, pondering something pleasantly: her eyes looking up and to the side as she thinks, eyebrows relaxed with one raised slightly, lips softly closed with a faint curious smile. Friendly, not frowning.",
    "smile": "Give her a gentle, warm smile she could keep for a while: her eyes open and soft, the lower lids lifted a little, eyebrows relaxed, a closed-mouth smile.",
    "dizzy": "Make her dizzy and dazed, as if she had just been shaken hard: her eyes squeezed shut in a wince, eyebrows tilted up in the middle, a small wavy open mouth.",
    "shy": "Make her shy: a deep blush across her cheeks, eyebrows raised slightly in the middle, a small embarrassed smile, eyes open looking slightly to the side.",
}


def edit(input_name, prompt, seed):
    body = json.dumps({"workflow": "qwen-image-2.1-edit",
                       "parameters": {"input_image": input_name, "prompt": prompt + KEEP, "seed": seed}}).encode()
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


def main():
    from PIL import Image
    name, wanted = sys.argv[1], sys.argv[2:]
    folder = CHARACTERS / name / "seeds"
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
