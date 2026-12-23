"""The scene behind her on the Tab5 (ADR-015): a picture of the whole screen, for its SD card (xiaoman/scenes/). Each
girl has her own, the place she lives in; one without a picture yet has a plain evening sky.

- `make`: the local Qwen draws the ideas for her (IDEAS), each shown with her in front as the Tab5 draws her, on one
  sheet to pick from: logs/scenes/<name>/, sheet.jpg.
- `take`: keeps the one picked: characters/<name>/scene.png.
- without either: her scene's file for the card, board/tab5/scenes/<name>.bin. An LVGL image: a header of 12 bytes, then
  the pixels as the panel has them (RGB565), dithered so a soft sky has no bands.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_scene.py <name> [make [idea ...] | take <idea> N]
"""

import functools
import io
import json
import pathlib
import struct
import sys
import time

import numpy as np
from PIL import Image, ImageDraw

HERE = pathlib.Path(__file__).parent
CHARACTERS, OUT = HERE / "characters", HERE / "board" / "tab5" / "scenes"
WORK = HERE.parents[1] / "logs" / "scenes"
SIZE = (1280, 720)
TRIES, SEED = 2, 7100

# What every scene keeps: she is drawn over its left half, the box over its lower right
STYLE = ("Anime visual novel background art, wide shot at eye level, clean detailed painting, soft light. {idea} The left half "
         "is simple and softly lit, a little out of focus. The lower third is quiet and dark. Empty scene: no people, no "
         "characters, no text, no letters, no watermark, no frame.")
IDEAS = {
    "deepseek": {
        "server": "Inside a tidy modern server room: rows of tall dark server racks with small blue and teal status lights, neat "
                  "bundles of cables, a polished floor with soft reflections, cool pale blue light from the ceiling at the left.",
        "home": "The living room of a cosy home in the evening: a sofa, a bookshelf, a floor lamp with warm light, a window with "
                "light curtains and a blue dusk sky at the right, a plain pale wall at the left.",
    },
}


def evening():
    """A low sun, darker at the ground: for a girl who has no scene of her own yet."""
    w, h = SIZE
    y, x = np.mgrid[0:h, 0:w] + .5
    t = np.hypot((x - .78 * w) / 900, (y - .12 * h) / 500)
    at, colours = [0, .28, .58, 1], [(0xff, 0xcf, 0x9e), (0xf0, 0x9a, 0x86), (0x8f, 0x6a, 0x9c), (0x39, 0x40, 0x6f)]
    sky = np.stack([np.interp(t, at, [c[i] for c in colours]) for i in range(3)], -1)
    ground = np.clip((y / h - .45) / .55, 0, 1)[..., None] * 0xd0 / 255
    return Image.fromarray((sky * (1 - ground) + np.array((0x17, 0x1b, 0x35)) * ground).round().astype(np.uint8))


def picture(name):
    path = CHARACTERS / name / "scene.png"
    if not path.exists():
        return evening()
    img = Image.open(path).convert("RGB")
    if img.size != SIZE:
        raise SystemExit(f"{path} is {img.size[0]} x {img.size[1]}, not {SIZE[0]} x {SIZE[1]}")
    return img


def dithered(img):
    """A scene as the panel has it (RGB565), each channel dithered over 8 x 8 pixels (an ordered pattern: it does not
    crawl)."""
    m = np.array([[0]])
    for _ in range(3):
        m = np.block([[4 * m, 4 * m + 2], [4 * m + 3, 4 * m + 1]])
    m = np.tile((m + .5) / 64, (SIZE[1] // 8, SIZE[0] // 8))
    a = np.asarray(img).astype(float)
    r, g, b = (np.minimum(a[..., i] / 255 * top + m, top).astype(np.uint16) for i, top in enumerate((31, 63, 31)))
    return r << 11 | g << 5 | b


@functools.lru_cache
def rgb565(name):
    return dithered(picture(name))


def rgb565_part(size, name):
    """The scene's top left corner, where she is drawn."""
    return rgb565(name)[:size[1], :size[0]]


def part(size, name):
    return picture(name).crop((0, 0, *size)).convert("RGBA")


def draw(prompt, seed):
    """One picture from the local service's Qwen, the size of the screen."""
    from image_service import SERVICE, request
    body = json.dumps({"workflow": "qwen-image-2.1-t2i",
                       "parameters": {"prompt": prompt, "seed": seed, "width": SIZE[0], "height": SIZE[1]}}).encode()
    job = json.loads(request("POST", "/project/generate", body, {"Content-Type": "application/json"}))
    url = (job.get("job_url") or f"/project/jobs/{job['job_id']}").replace(SERVICE, "")
    while (state := json.loads(request("GET", url)))["state"] not in ("succeeded", "failed"):
        time.sleep(2)
    if state["state"] == "failed":
        raise SystemExit(json.dumps(state)[:800])
    img = Image.open(io.BytesIO(request("GET", state["outputs"][0]["url"].replace(SERVICE, "")))).convert("RGB")
    return img if img.size == SIZE else img.resize(SIZE, Image.LANCZOS)


def with_her(name, scene):
    """A scene as the Tab5 would show it: her smiling in front, the box and the input line where they will be."""
    import bake_board
    import render
    design = render.Design(name, "tab5")
    behind = dithered(scene)
    design.behind = behind[:design.size[1], :design.size[0]]
    smile = json.loads((HERE / "animation.json").read_text(encoding="utf-8"))["expressions"]["smile"]
    out = Image.fromarray(render.expand(behind))
    out.paste(design.draw(render.frame(smile)), (0, 0))
    d = ImageDraw.Draw(out)
    d.rounded_rectangle((410, 430, 1255, 629), 18, "#171a34")
    d.rounded_rectangle((24, 646, 1255, 707), 14, "#faf8ff")
    return out


def make(name, ideas):
    to = WORK / name
    to.mkdir(parents=True, exist_ok=True)
    for idea in ideas:
        for n in range(1, TRIES + 1):
            t0 = time.time()
            draw(STYLE.format(idea=IDEAS[name][idea]), SEED + n).save(to / f"{idea}_{n}.png")
            print(f"{idea} {n}: {time.time() - t0:.0f} s", flush=True)
    sheet(name, ideas)


def sheet(name, ideas):
    w, h = SIZE[0] // 2, SIZE[1] // 2
    out = Image.new("RGB", (TRIES * w, len(ideas) * (h + 24)), "white")
    d = ImageDraw.Draw(out)
    for row, idea in enumerate(ideas):
        for n in range(1, TRIES + 1):
            shown = with_her(name, Image.open(WORK / name / f"{idea}_{n}.png").convert("RGB"))
            shown.save(WORK / name / f"{idea}_{n}_with_her.jpg", quality=92)
            d.text(((n - 1) * w + 6, row * (h + 24) + 6), f"{idea} {n}", fill="black")
            out.paste(shown.resize((w, h), Image.LANCZOS), ((n - 1) * w, row * (h + 24) + 24))
    out.save(WORK / name / "sheet.jpg", quality=92)
    print(WORK / name / "sheet.jpg")


def store(name):
    OUT.mkdir(parents=True, exist_ok=True)
    w, h = SIZE
    head = struct.pack("<BBHHHHH", 0x19, 0x12, 0, w, h, w * 2, 0)      # lv_image_header_t: its magic, RGB565
    (OUT / f"{name}.bin").write_bytes(head + rgb565(name).astype("<u2").tobytes())
    print(OUT / f"{name}.bin")


def main():
    name, args = sys.argv[1], sys.argv[2:]
    if args[:1] == ["make"]:
        make(name, args[1:] or list(IDEAS[name]))
        return
    if args[:1] == ["take"]:
        Image.open(WORK / name / f"{args[1]}_{args[2]}.png").convert("RGB").save(CHARACTERS / name / "scene.png")
    store(name)


if __name__ == "__main__":
    main()
